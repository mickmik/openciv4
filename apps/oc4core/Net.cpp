#include "Net.h"

#include <winsock2.h>
#include <ws2tcpip.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cerrno>
#include <cstring>
#include <format>
#include <map>
#include <stdexcept>
#include <utility>

#ifndef _WIN32
#include <fcntl.h>
#endif

#pragma comment(lib, "ws2_32.lib")

namespace oc4::host
{
	namespace
	{
		enum : uint8_t
		{
			kHello = 1,   // a player to the host: here I am
			kWelcome = 2, // the host to a player: your seat, the humans, the game
			kSubmit = 3,  // a player to the host: an order
			kFrame = 4,   // the host to everyone: a frame's orders
			kAck = 5,     // a player to the host: a frame run (with the checksum, now and then)
			kPing = 6,    // either way, every second: still here (read and dropped)
			kNotice = 7,  // the host to everyone: of the game itself (Net::Notice, the seats it is about)
			kGame = 8,    // the host to a player who said hello: what its game is played with (Net::setGame)
			kPick = 9,    // a player to the host, in the waiting room before a new game: its leader and civilization
			kLobby = 10,  // the host to each player then: who is there and what each chose (Net::Lobby)
			kPause = 11,  // a player to the host: the Pause key (its seat)
			kRetire = 12, // a player to the host: it retires, the AI takes its seat
			kLobbyChat = 13, // a player to the host, in the waiting room: a line said there
			kBye = 14,    // the host to a player it sends away: why (a wrong password, kicked, a game under way)
			kSeats = 15,  // the host to a player who came to a game under way: the AI's seats it may take
			kTakeover = 16, // that player to the host: the seat it takes
		};

		// A link that says nothing for this long is gone, though its socket is still open: a
		// computer asleep, a network lost (TCP alone would wait for ever, and the game with it).
		// OC4_MP_TIMEOUT=<seconds> changes it.
		constexpr auto kPingEvery = std::chrono::seconds(1);
		int timeoutSeconds()
		{
			static const int seconds = [] {
				const char* s = std::getenv("OC4_MP_TIMEOUT");
				const int v = s ? std::atoi(s) : 0;
				return v > 0 ? v : 20;
			}();
			return seconds;
		}

		// Every link's socket: no delay, the timeouts both ways, keepalive, and no SIGPIPE (which
		// would end the program on a send to a player who has just left).
		void prepare(SOCKET s)
		{
			const int on = 1;
			setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&on), sizeof(on));
			setsockopt(s, SOL_SOCKET, SO_KEEPALIVE, reinterpret_cast<const char*>(&on), sizeof(on));
#ifdef _WIN32
			const DWORD ms = DWORD(timeoutSeconds()) * 1000;
			setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&ms), sizeof(ms));
			setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&ms), sizeof(ms));
#else
			const timeval tv{ timeoutSeconds(), 0 };
			setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
			setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
#endif
#ifdef SO_NOSIGPIPE
			setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof(on));
#endif
		}

#ifdef MSG_NOSIGNAL
		constexpr int kSendFlags = MSG_NOSIGNAL;
#else
		constexpr int kSendFlags = 0;
#endif

		// (how many frames the host may run ahead of the slowest player)
		constexpr uint32_t kMaxLead = 8;
		constexpr auto kFrameTime = std::chrono::milliseconds(33);

		std::condition_variable g_welcomed;

		void startWinsock()
		{
			static const bool started = [] {
				WSADATA data;
				return WSAStartup(MAKEWORD(2, 2), &data) == 0;
			}();
			if (!started)
				throw std::runtime_error("multiplayer: no Winsock");
		}

		void put32(Net::Bytes& b, uint32_t v)
		{
			for (int i = 0; i < 4; ++i)
				b.push_back(std::byte((v >> (8 * i)) & 0xFF));
		}

		struct Cursor
		{
			const Net::Bytes& b;
			size_t at = 0;
			bool ok = true;
			uint32_t u32()
			{
				if (at + 4 > b.size())
				{
					ok = false;
					return 0;
				}
				uint32_t v = 0;
				for (int i = 0; i < 4; ++i)
					v |= uint32_t(b[at + i]) << (8 * i);
				at += 4;
				return v;
			}
			Net::Bytes bytes(size_t n)
			{
				if (at + n > b.size())
				{
					ok = false;
					return {};
				}
				Net::Bytes out(b.begin() + ptrdiff_t(at), b.begin() + ptrdiff_t(at + n));
				at += n;
				return out;
			}
			std::string text()
			{
				const Net::Bytes t = bytes(u32());
				return std::string(reinterpret_cast<const char*>(t.data()), t.size());
			}
		};

		void putText(Net::Bytes& b, const std::string& text)
		{
			put32(b, uint32_t(text.size()));
			for (const char c : text)
				b.push_back(std::byte(c));
		}

		// Whether a send or a receive that failed was only cut short by a signal (a child process
		// that ended, say): with the timeouts set the system does not start it again by itself, off
		// Windows, and it is no sign of a link gone.
		bool interrupted()
		{
#ifdef _WIN32
			return false;
#else
			return errno == EINTR;
#endif
		}

		// A connect that gives up after so many milliseconds, or as soon as `cancel` is set (a
		// plain one may wait minutes for a computer that does not answer).
		bool connectWithin(SOCKET s, const sockaddr* to, int size, int milliseconds, const std::atomic<bool>& cancel)
		{
#ifdef _WIN32
			u_long mode = 1;
			ioctlsocket(s, FIONBIO, &mode);
#else
			const int flags = fcntl(s, F_GETFL, 0);
			fcntl(s, F_SETFL, flags | O_NONBLOCK);
#endif
			::connect(s, to, size);
			bool linked = false;
			for (int waited = 0; waited < milliseconds && !cancel && !linked; waited += 200)
			{
				fd_set writable, failed;
				FD_ZERO(&writable);
				FD_ZERO(&failed);
				FD_SET(s, &writable);
				FD_SET(s, &failed);
				timeval wait{ 0, 200000 };
				if (::select(int(s) + 1, nullptr, &writable, &failed, &wait) <= 0)
					continue;
				int error = 0;
				socklen_t length = sizeof(error);
				linked = getsockopt(s, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&error), &length) == 0 && error == 0;
				if (!linked)
					break;
			}
#ifdef _WIN32
			mode = 0;
			ioctlsocket(s, FIONBIO, &mode);
#else
			fcntl(s, F_SETFL, flags);
#endif
			return linked;
		}

		bool sendAll(SOCKET s, const char* data, size_t size)
		{
			while (size > 0)
			{
				const int n = ::send(s, data, int(std::min<size_t>(size, 1 << 20)), kSendFlags);
				if (n < 0 && interrupted())
					continue;
				if (n <= 0)
					return false;
				data += n;
				size -= size_t(n);
			}
			return true;
		}

		bool recvAll(SOCKET s, char* data, size_t size)
		{
			while (size > 0)
			{
				const int n = ::recv(s, data, int(std::min<size_t>(size, 1 << 20)), 0);
				if (n < 0 && interrupted())
					continue;
				if (n <= 0)
					return false;
				data += n;
				size -= size_t(n);
			}
			return true;
		}
	}

	struct Net::Link
	{
		SOCKET socket = INVALID_SOCKET;
		int seat = -1;
		int wanted = -1; // (the host's: the seat the player asks for again)
		std::mutex sending;
		std::thread reader;
		std::atomic<bool> alive = true;
		std::atomic<uint32_t> acked = 0; // frames it has run
		Net::LobbyPick pick; // (the host's, in the waiting room: what the player chose)
		bool retired = false;             // (the host's: it said it retires, before its link went)

		bool send(uint8_t type, const Bytes& payload)
		{
			Bytes head;
			put32(head, uint32_t(payload.size() + 1));
			head.push_back(std::byte(type));
			std::lock_guard lock(sending);
			return alive && sendAll(socket, reinterpret_cast<const char*>(head.data()), head.size()) &&
				sendAll(socket, reinterpret_cast<const char*>(payload.data()), payload.size());
		}

		bool receive(uint8_t& type, Bytes& payload)
		{
			char head[4];
			if (!recvAll(socket, head, 4))
				return false;
			uint32_t size = 0;
			std::memcpy(&size, head, 4);
			if (size == 0 || size > (256u << 20))
				return false;
			Bytes all(size);
			if (!recvAll(socket, reinterpret_cast<char*>(all.data()), size))
				return false;
			type = uint8_t(all[0]);
			payload.assign(all.begin() + 1, all.end());
			return true;
		}
	};

	Net& Net::get()
	{
		static Net net;
		return net;
	}

	void Net::listen(uint16_t port)
	{
		startWinsock();
		const SOCKET s = ::socket(AF_INET6, SOCK_STREAM, IPPROTO_TCP);
		if (s == INVALID_SOCKET)
			throw std::runtime_error("multiplayer: no socket");
		DWORD v6only = 0; // (IPv4 players too)
		setsockopt(s, IPPROTO_IPV6, IPV6_V6ONLY, reinterpret_cast<const char*>(&v6only), sizeof(v6only));
#ifndef _WIN32
		// (the port again at once, though the links of a game just closed on it still wait out their
		// end: a host that makes the game chosen in its room, or starts one again, listens again
		// right after. Windows lets it be bound so already; its SO_REUSEADDR would let another
		// program take it.)
		int reuse = 1;
		setsockopt(s, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse), sizeof(reuse));
#endif
		sockaddr_in6 addr{};
		addr.sin6_family = AF_INET6;
		addr.sin6_port = htons(port);
		addr.sin6_addr = in6addr_any;
		if (::bind(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 || ::listen(s, 8) != 0)
		{
			closesocket(s);
			throw std::runtime_error(std::format("multiplayer: cannot listen on port {}", port));
		}
		m_listener = uintptr_t(s);
		m_host = true;
	}

	void Net::acceptPlayers(int count, const std::function<bool(int)>& waiting)
	{
		for (int i = 0; i < count; ++i)
		{
			std::printf("  multiplayer: waiting for player %d of %d\n", i + 2, count + 1);
			for (;;)
			{
				// (a player who came and went again while the others are waited for: its place is
				// free again; its link is kept aside until the end, the pings may still hold it)
				{
					std::lock_guard lock(m_mutex);
					const auto gone = std::find_if(m_links.begin(), m_links.end(), [](const auto& link) { return !link->alive; });
					if (gone != m_links.end())
					{
						std::printf("  multiplayer: a player left before the game began\n");
						m_gone.push_back(std::move(*gone));
						m_links.erase(gone);
						--i;
					}
				}
				fd_set ready;
				FD_ZERO(&ready);
				FD_SET(SOCKET(m_listener), &ready);
				timeval wait{ 0, 20000 }; // (the window's frames between: often enough for its buttons)
				// (the highest socket and one: Windows does not read it, the others wait on none without it)
				if (::select(int(m_listener) + 1, &ready, nullptr, nullptr, &wait) > 0)
					break;
				if (waiting && !waiting(i))
					throw std::runtime_error("multiplayer: the host gave up waiting for the others");
			}
			const SOCKET s = ::accept(SOCKET(m_listener), nullptr, nullptr);
			if (s == INVALID_SOCKET)
				throw std::runtime_error("multiplayer: accept failed");
			auto link = greet(s);
			if (!link)
			{
				--i;
				continue;
			}
			std::printf("  multiplayer: player %d joined\n", i + 2);
			{
				std::lock_guard lock(m_mutex);
				m_links.push_back(std::move(link));
			}
			startPinging();
		}
	}

	std::unique_ptr<Net::Link> Net::greet(uintptr_t socket)
	{
		const SOCKET s = SOCKET(socket);
		prepare(s);
		auto link = std::make_unique<Link>();
		link->socket = s;
		uint8_t type = 0;
		Bytes payload;
		if (!link->receive(type, payload) || type != kHello)
		{
			closesocket(s);
			return nullptr;
		}
		// (its game: what it plays with, when it says; an older player says nothing of it)
		std::optional<std::string> game;
		if (Cursor c{ payload }; payload.size() >= 4)
		{
			link->wanted = int(c.u32());
			if (payload.size() > 4)
				if (std::string g = c.text(); c.ok)
					game = std::move(g);
		}
		// The host's own game, for the player to see whether it plays with the same. A player
		// with another is not one of the game's: it goes once it has heard (the link kept aside
		// until then: closed now, what it is sent might not reach it).
		Bytes ours;
		putText(ours, m_game);
		link->send(kGame, ours);
		if (game && *game != m_game)
		{
			std::printf("  multiplayer: a player with another game came, and goes again\n");
			std::lock_guard lock(m_mutex);
			m_gone.push_back(std::move(link));
			return nullptr;
		}
		if (!passwordOk(payload))
		{
			std::printf("  multiplayer: a player came with a wrong password, and goes again\n");
			Bytes why;
			put32(why, uint32_t(kByeWrongPassword));
			link->send(kBye, why);
			std::lock_guard lock(m_mutex);
			m_gone.push_back(std::move(link));
			return nullptr;
		}
		return link;
	}

	bool Net::passwordOk(const Bytes& hello) const
	{
		// (the seat, the game, then the password: none from an older player, or without one)
		Cursor c{ hello };
		c.u32();
		if (hello.size() > 4)
			c.text();
		std::string said;
		if (c.ok && c.at < hello.size())
			said = c.text();
		return m_password.empty() || (c.ok && said == m_password);
	}

	void Net::kick(int seat)
	{
		if (!m_host || seat <= 0)
			return;
		Link* found = nullptr;
		{
			std::lock_guard lock(m_mutex);
			for (auto& link : m_links)
				if (link->seat == seat && link->alive)
					found = link.get();
		}
		if (!found)
			return;
		std::printf("  multiplayer: the host sends the player at seat %d away\n", seat);
		Bytes why;
		put32(why, uint32_t(kByeKicked));
		found->send(kBye, why);
		lose(*found);
	}

	bool Net::acceptNewcomer(bool allowed)
	{
		if (!m_host || m_listener == ~uintptr_t(0))
			return false;
		fd_set ready;
		FD_ZERO(&ready);
		FD_SET(SOCKET(m_listener), &ready);
		timeval none{ 0, 0 };
		if (::select(int(m_listener) + 1, &ready, nullptr, nullptr, &none) <= 0)
			return false;
		const SOCKET s = ::accept(SOCKET(m_listener), nullptr, nullptr);
		if (s == INVALID_SOCKET)
			return false;
		auto link = greet(s);
		if (!link)
			return false;
		if (!allowed)
		{
			std::printf("  multiplayer: a player came to the game under way, which takes no one (Take over AI is off)\n");
			Bytes why;
			put32(why, uint32_t(kByeInProgress));
			link->send(kBye, why);
			std::lock_guard lock(m_mutex);
			m_gone.push_back(std::move(link));
			return false;
		}
		std::printf("  multiplayer: a player came to the game under way, to take over an AI\n");
		std::lock_guard lock(m_mutex);
		Link& l = *link;
		m_newcomers.push_back(std::move(link));
		l.reader = std::thread([this, &l] { readLoop(l); });
		return true;
	}

	void Net::offerSeats(const std::vector<std::pair<int, std::string>>& seats)
	{
		Bytes b;
		put32(b, uint32_t(seats.size()));
		for (const auto& [seat, text] : seats)
		{
			put32(b, uint32_t(seat));
			putText(b, text);
		}
		std::vector<Link*> links;
		{
			std::lock_guard lock(m_mutex);
			for (auto& link : m_newcomers)
				links.push_back(link.get());
		}
		for (Link* link : links)
			if (link->alive && !link->send(kSeats, b))
				lose(*link);
	}

	std::optional<int> Net::takeTakeover()
	{
		std::lock_guard lock(m_mutex);
		return std::exchange(m_takeover, std::nullopt);
	}

	std::optional<std::vector<std::pair<int, std::string>>> Net::takeoverSeats() const
	{
		std::lock_guard lock(m_mutex);
		return m_offered;
	}

	void Net::chooseTakeover(int seat)
	{
		m_takeoverSeat = seat;
		Bytes b;
		put32(b, uint32_t(seat));
		std::lock_guard lock(m_mutex);
		if (!m_links.empty() && m_links.front()->alive)
			m_links.front()->send(kTakeover, b);
	}

	void Net::openLobby(int humans, int players, LobbyPick host, std::string summary)
	{
		std::lock_guard lock(m_mutex);
		m_lobby = {};
		m_lobby.mine = 0;
		m_lobby.summary = std::move(summary);
		m_lobby.players = players;
		for (int seat = 0; seat < humans; ++seat)
			m_lobby.seats.push_back({ seat, seat == 0, seat == 0 ? host : LobbyPick{} });
		m_lobbyChanged = true;
	}

	void Net::pickInLobby(LobbyPick pick)
	{
		if (m_host)
		{
			std::lock_guard lock(m_mutex);
			if (!m_lobby.seats.empty())
			{
				m_lobby.seats[0].pick = std::move(pick);
				m_lobbyChanged = true;
			}
			return;
		}
		Bytes b;
		putText(b, pick.leader);
		putText(b, pick.civilization);
		put32(b, uint32_t(pick.team));
		putText(b, pick.handicap);
		put32(b, pick.ready ? 1 : 0);
		std::lock_guard lock(m_mutex);
		if (!m_links.empty() && m_links.front()->alive)
			m_links.front()->send(kPick, b);
	}

	void Net::sayInLobby(const std::string& line)
	{
		if (line.empty())
			return;
		if (m_host)
		{
			std::lock_guard lock(m_mutex);
			m_lobby.chat.push_back(std::string("0\x1f") + line);
			if (m_lobby.chat.size() > 8)
				m_lobby.chat.erase(m_lobby.chat.begin());
			m_lobbyChanged = true;
			return;
		}
		Bytes b;
		putText(b, line);
		std::lock_guard lock(m_mutex);
		if (!m_links.empty() && m_links.front()->alive)
			m_links.front()->send(kLobbyChat, b);
	}

	void Net::changeLobby(int players, std::string summary)
	{
		std::lock_guard lock(m_mutex);
		m_lobby.players = players;
		m_lobby.summary = std::move(summary);
		++m_lobby.edits;
		for (LobbySeat& seat : m_lobby.seats)
			if (seat.seat != 0)
				seat.pick.ready = false;
		for (auto& link : m_links)
			link->pick.ready = false;
		m_lobbyChanged = true;
	}

	bool Net::lobbyFrame()
	{
		// (who comes: at most one a frame, the window's frames between)
		fd_set ready;
		FD_ZERO(&ready);
		FD_SET(SOCKET(m_listener), &ready);
		timeval none{ 0, 0 };
		if (::select(int(m_listener) + 1, &ready, nullptr, nullptr, &none) > 0)
			if (const SOCKET s = ::accept(SOCKET(m_listener), nullptr, nullptr); s != INVALID_SOCKET)
				if (auto link = greet(s))
				{
					std::lock_guard lock(m_mutex);
					auto free = std::find_if(m_lobby.seats.begin(), m_lobby.seats.end(), [](const LobbySeat& seat) { return !seat.here; });
					if (free == m_lobby.seats.end())
					{
						std::printf("  multiplayer: a player came, but every seat is taken\n");
						m_gone.push_back(std::move(link));
					}
					else
					{
						free->here = true;
						free->pick = {};
						link->seat = free->seat;
						std::printf("  multiplayer: player %d came to the waiting room\n", link->seat + 1);
						Link& l = *link;
						m_links.push_back(std::move(link));
						l.reader = std::thread([this, &l] { readLoop(l); });
						m_lobbyChanged = true;
					}
				}
		startPinging();
		// (who went, and what each chose)
		std::unique_lock lock(m_mutex);
		for (auto it = m_links.begin(); it != m_links.end();)
		{
			Link& l = **it;
			if (l.alive)
			{
				for (LobbySeat& seat : m_lobby.seats)
					if (seat.seat == l.seat && !(seat.pick == l.pick))
					{
						seat.pick = l.pick;
						m_lobbyChanged = true;
					}
				++it;
				continue;
			}
			std::printf("  multiplayer: player %d left the waiting room\n", l.seat + 1);
			for (LobbySeat& seat : m_lobby.seats)
				if (seat.seat == l.seat)
					seat = { seat.seat, false, {} };
			std::unique_ptr<Link> gone = std::move(*it);
			it = m_links.erase(it);
			lock.unlock();
			if (gone->reader.joinable())
				gone->reader.join();
			lock.lock();
			m_gone.push_back(std::move(gone));
			m_lobbyChanged = true;
		}
		if (!m_lobbyChanged)
			return false;
		m_lobbyChanged = false;
		// (each player told the room, with its own seat)
		for (auto& link : m_links)
		{
			Bytes b;
			put32(b, uint32_t(link->seat));
			put32(b, uint32_t(m_lobby.seats.size()));
			for (const LobbySeat& seat : m_lobby.seats)
			{
				put32(b, uint32_t(seat.seat));
				put32(b, seat.here ? 1 : 0);
				putText(b, seat.pick.leader);
				putText(b, seat.pick.civilization);
			}
			// (then, unknown to an older player: each seat's team, difficulty and readiness, the
			// host's settings, the chat)
			for (const LobbySeat& seat : m_lobby.seats)
			{
				put32(b, uint32_t(seat.pick.team));
				putText(b, seat.pick.handicap);
				put32(b, seat.pick.ready ? 1 : 0);
			}
			putText(b, m_lobby.summary);
			put32(b, uint32_t(m_lobby.chat.size()));
			for (const std::string& line : m_lobby.chat)
				putText(b, line);
			put32(b, uint32_t(m_lobby.players));
			put32(b, uint32_t(m_lobby.edits));
			link->send(kLobby, b);
		}
		return true;
	}

	std::optional<Net::Lobby> Net::lobby() const
	{
		std::lock_guard lock(m_mutex);
		if (m_lobby.seats.empty())
			return std::nullopt;
		return m_lobby;
	}

	void Net::launchLobby()
	{
		// (each player joins again, for its seat, the game made from the room once its host is up)
		Bytes b;
		put32(b, uint32_t(Notice::Rehost));
		put32(b, 0);
		std::vector<Link*> links;
		{
			std::lock_guard lock(m_mutex);
			for (auto& link : m_links)
				links.push_back(link.get());
		}
		for (Link* link : links)
			link->send(kNotice, b);
		stop();
		std::lock_guard lock(m_mutex);
		m_lobby = {};
	}

	void Net::welcome(const std::vector<int>& seats, const std::vector<int>& humans, const Bytes& save)
	{
		// (a player who had a seat in this game gets it again; the others the seats left, in the
		// order they came)
		std::vector<int> left = seats;
		for (auto& link : m_links)
		{
			link->seat = -1;
			if (const auto mine = std::find(left.begin(), left.end(), link->wanted); mine != left.end())
			{
				link->seat = *mine;
				left.erase(mine);
			}
		}
		for (auto& link : m_links)
			if (link->seat < 0 && !left.empty())
			{
				link->seat = left.front();
				left.erase(left.begin());
			}
		for (auto& l : m_links)
		{
			Link& link = *l;
			if (link.seat < 0)
				continue;
			Bytes b;
			put32(b, uint32_t(link.seat));
			put32(b, uint32_t(humans.size()));
			for (const int h : humans)
				put32(b, uint32_t(h));
			put32(b, uint32_t(save.size()));
			b.insert(b.end(), save.begin(), save.end());
			if (!link.send(kWelcome, b))
				throw std::runtime_error("multiplayer: a player left before the game began");
		}
	}

	void Net::join(const std::string& address, int wantedSeat)
	{
		startWinsock();
		const size_t colon = address.rfind(':');
		const std::string name = colon == std::string::npos ? address : address.substr(0, colon);
		const std::string port = colon == std::string::npos ? "2056" : address.substr(colon + 1);
		addrinfo hints{}, *found = nullptr;
		hints.ai_socktype = SOCK_STREAM;
		hints.ai_protocol = IPPROTO_TCP;
		if (getaddrinfo(name.c_str(), port.c_str(), &hints, &found) != 0 || !found)
			throw std::runtime_error("multiplayer: no such host " + address);
		{
			// (no welcome left from a join given up)
			std::lock_guard lock(m_mutex);
			m_welcomes.clear();
			m_notices.clear();
			m_rehost = false;
			m_hostGame.reset();
			m_lobby = {};
			m_bye = 0;
			m_offered.reset();
		}
		// (the host may still be loading its game: half a minute of tries, each given up after a few
		// seconds, and all of them as soon as the player cancels: cancelJoin)
		m_cancelJoin = false;
		SOCKET s = INVALID_SOCKET;
		for (int attempt = 0; attempt < 30 && s == INVALID_SOCKET && !m_cancelJoin; ++attempt)
		{
			for (int wait = 0; attempt > 0 && wait < 10 && !m_cancelJoin; ++wait)
				std::this_thread::sleep_for(std::chrono::milliseconds(100));
			for (addrinfo* a = found; a && s == INVALID_SOCKET && !m_cancelJoin; a = a->ai_next)
			{
				s = ::socket(a->ai_family, a->ai_socktype, a->ai_protocol);
				if (s != INVALID_SOCKET && !connectWithin(s, a->ai_addr, int(a->ai_addrlen), 4000, m_cancelJoin))
				{
					closesocket(s);
					s = INVALID_SOCKET;
				}
			}
		}
		freeaddrinfo(found);
		if (m_cancelJoin)
		{
			if (s != INVALID_SOCKET)
				closesocket(s);
			throw std::runtime_error("multiplayer: cancelled");
		}
		if (s == INVALID_SOCKET)
			throw std::runtime_error("multiplayer: cannot reach " + address);
		prepare(s);
		auto link = std::make_unique<Link>();
		link->socket = s;
		Bytes hello;
		put32(hello, uint32_t(wantedSeat));
		putText(hello, m_game);
		putText(hello, m_password);
		link->send(kHello, hello);
		{
			std::lock_guard lock(m_mutex);
			m_links.push_back(std::move(link));
		}
		m_host = false;
		Link& host = *m_links.back();
		host.reader = std::thread([this, &host] { readLoop(host); });
		startPinging();
	}

	void Net::cancelJoin()
	{
		m_cancelJoin = true;
		// (linked already and waiting to be welcomed: the link dropped, which awaitWelcome hears of)
		std::vector<Link*> links;
		{
			std::lock_guard lock(m_mutex);
			for (auto& link : m_links)
				links.push_back(link.get());
		}
		for (Link* link : links)
			lose(*link);
		std::lock_guard lock(m_mutex);
		g_welcomed.notify_all();
	}

	Net::Welcome Net::awaitWelcome()
	{
		std::unique_lock lock(m_mutex);
		const auto otherGame = [&] { return m_hostGame && *m_hostGame != m_game; };
		g_welcomed.wait(lock, [&] { return !m_welcomes.empty() || m_rehost || otherGame() || m_bye != 0 || (!m_links.empty() && !m_links.front()->alive); });
		if (m_welcomes.empty() && otherGame())
			throw OtherGame(*m_hostGame);
		if (m_welcomes.empty() && m_bye == kByeWrongPassword)
			throw std::runtime_error("multiplayer: wrong password");
		if (m_welcomes.empty() && m_bye == kByeKicked)
			throw std::runtime_error("multiplayer: kicked");
		if (m_welcomes.empty() && m_bye == kByeInProgress)
			throw std::runtime_error("multiplayer: in progress");
		if (m_welcomes.empty() && m_rehost)
			throw std::runtime_error("multiplayer: rehost");
		if (m_welcomes.empty())
			throw std::runtime_error("multiplayer: the host closed the link");
		Welcome w = std::move(m_welcomes.front());
		m_welcomes.pop_front();
		return w;
	}

	void Net::start()
	{
		m_active = true;
		m_running = true;
		if (!m_host)
			return;
		for (auto& link : m_links)
		{
			Link& l = *link;
			l.reader = std::thread([this, &l] { readLoop(l); });
		}
		m_producer = std::thread([this] { produceLoop(); });
	}

	void Net::stop()
	{
		m_running = false;
		m_active = false;
		m_pinging = false;
		if (m_pinger.joinable())
			m_pinger.join();
		for (auto& link : m_links)
		{
			link->alive = false;
			shutdown(link->socket, SD_BOTH);
			closesocket(link->socket);
		}
		if (m_listener != ~uintptr_t(0))
			closesocket(SOCKET(m_listener));
		if (m_producer.joinable())
			m_producer.join();
		for (auto& link : m_links)
			if (link->reader.joinable())
				link->reader.join();
		m_links.clear();
		for (auto& link : m_newcomers)
		{
			link->alive = false;
			shutdown(link->socket, SD_BOTH);
			if (link->reader.joinable())
				link->reader.join();
			closesocket(link->socket);
		}
		m_newcomers.clear();
		m_takeover.reset();
		for (auto& link : m_gone)
			closesocket(link->socket);
		m_gone.clear();
	}

	void Net::readLoop(Link& link)
	{
		uint8_t type = 0;
		Bytes payload;
		while (link.receive(type, payload))
		{
			Cursor c{ payload };
			if (type == kGame && !m_host)
			{
				std::string game = c.text();
				if (!c.ok)
					break;
				std::lock_guard lock(m_mutex);
				m_hostGame = std::move(game);
				g_welcomed.notify_all();
			}
			else if (type == kLobby && !m_host)
			{
				Lobby lobby;
				lobby.mine = int(c.u32());
				const uint32_t n = c.u32();
				for (uint32_t i = 0; i < n && c.ok; ++i)
				{
					LobbySeat seat;
					seat.seat = int(c.u32());
					seat.here = c.u32() != 0;
					seat.pick.leader = c.text();
					seat.pick.civilization = c.text();
					lobby.seats.push_back(std::move(seat));
				}
				if (!c.ok)
					break;
				if (c.at < payload.size())
				{
					for (LobbySeat& seat : lobby.seats)
					{
						seat.pick.team = int(c.u32());
						seat.pick.handicap = c.text();
						seat.pick.ready = c.u32() != 0;
					}
					lobby.summary = c.text();
					const uint32_t lines = c.u32();
					for (uint32_t i = 0; i < lines && c.ok; ++i)
						lobby.chat.push_back(c.text());
					lobby.players = int(c.u32());
					if (!c.ok)
						break;
					if (c.at < payload.size())
						lobby.edits = int(c.u32());
				}
				std::lock_guard lock(m_mutex);
				m_lobby = std::move(lobby);
			}
			else if (type == kBye && !m_host)
			{
				m_bye = int(c.u32());
				std::lock_guard lock(m_mutex);
				g_welcomed.notify_all();
			}
			else if (type == kSeats && !m_host)
			{
				std::vector<std::pair<int, std::string>> seats;
				const uint32_t n = c.u32();
				for (uint32_t i = 0; i < n && c.ok && i < 64; ++i)
				{
					const int seat = int(c.u32());
					seats.emplace_back(seat, c.text());
				}
				if (!c.ok)
					break;
				std::lock_guard lock(m_mutex);
				m_offered = std::move(seats);
			}
			else if (type == kTakeover && m_host)
			{
				const int seat = int(c.u32());
				std::lock_guard lock(m_mutex);
				m_takeover = seat;
			}
			else if (type == kPause && m_host)
				togglePause(int(c.u32()));
			else if (type == kRetire && m_host)
				link.retired = true;
			else if (type == kPick && m_host)
			{
				LobbyPick pick;
				pick.leader = c.text();
				pick.civilization = c.text();
				if (!c.ok)
					break;
				if (c.at < payload.size())
				{
					pick.team = int(c.u32());
					pick.handicap = c.text();
					pick.ready = c.u32() != 0;
				}
				std::lock_guard lock(m_mutex);
				link.pick = std::move(pick);
			}
			else if (type == kLobbyChat && m_host)
			{
				std::string line = c.text();
				if (!c.ok)
					break;
				std::lock_guard lock(m_mutex);
				m_lobby.chat.push_back(std::to_string(link.seat) + "\x1f" + line.substr(0, 300));
				if (m_lobby.chat.size() > 8)
					m_lobby.chat.erase(m_lobby.chat.begin());
				m_lobbyChanged = true;
			}
			else if (type == kWelcome && !m_host)
			{
				Welcome w;
				w.seat = int(c.u32());
				const uint32_t n = c.u32();
				for (uint32_t i = 0; i < n && c.ok; ++i)
					w.humans.push_back(int(c.u32()));
				w.save = c.bytes(c.u32());
				if (!c.ok)
					break;
				std::lock_guard lock(m_mutex);
				m_welcomes.push_back(std::move(w));
				g_welcomed.notify_all();
			}
			else if (type == kFrame && !m_host)
			{
				Frame f;
				f.number = c.u32();
				const uint32_t n = c.u32();
				for (uint32_t i = 0; i < n && c.ok; ++i)
					f.commands.push_back(c.bytes(c.u32()));
				if (!c.ok)
					break;
				deliver(std::move(f));
			}
			else if (type == kNotice && !m_host)
			{
				Told told;
				told.what = static_cast<Notice>(c.u32());
				const uint32_t n = c.u32();
				for (uint32_t i = 0; i < n && c.ok; ++i)
					told.seats.push_back(int(c.u32()));
				if (!c.ok)
					break;
				std::lock_guard lock(m_mutex);
				if (told.what == Notice::Rehost)
					m_rehost = true;
				if (told.what == Notice::Paused)
					m_userPause = told.seats.empty() ? 0 : told.seats.front();
				if (told.what == Notice::Resumed)
					m_userPause = -1;
				m_notices.push_back(std::move(told));
				g_welcomed.notify_all();
			}
			else if (type == kSubmit && m_host)
			{
				std::lock_guard lock(m_mutex);
				m_pending.push_back(std::move(payload));
			}
			else if (type == kAck && m_host)
			{
				const uint32_t frame = c.u32();
				const int checksum = int(c.u32());
				const bool has = c.u32() != 0;
				link.acked = frame + 1;
				if (has)
				{
					std::lock_guard lock(m_mutex);
					m_theirs.push_back({ link.seat, frame, checksum });
					compareChecksums();
				}
			}
		}
		lose(link);
		if (!m_host)
		{
			std::lock_guard lock(m_mutex);
			g_welcomed.notify_all();
		}
	}

	// A link gone, however it went (closed, silent too long, a send that failed): once only, so
	// the host always hands the seat to the AI and a player always hears the host has left.
	void Net::lose(Link& link)
	{
		if (!link.alive.exchange(false))
			return;
		shutdown(link.socket, SD_BOTH); // (its reader, waiting in recv, wakes up)
		std::lock_guard lock(m_mutex);
		if (m_host)
		{
			if (m_running && link.seat >= 0)
			{
				std::printf("  multiplayer: player at seat %d %s\n", link.seat, link.retired ? "retired" : "left");
				std::fflush(stdout);
				(link.retired ? m_retiredSeats : m_lostSeats).push_back(link.seat);
			}
		}
		else
		{
			if (m_running)
			{
				m_problem = "the host has left";
				std::printf("  multiplayer: the host has left\n");
				std::fflush(stdout);
			}
			g_welcomed.notify_all();
		}
	}

	void Net::startPinging()
	{
		if (m_pinging.exchange(true))
			return;
		m_pinger = std::thread([this] { pingLoop(); });
	}

	void Net::pingLoop()
	{
		auto next = std::chrono::steady_clock::now();
		while (m_pinging)
		{
			next += kPingEvery;
			while (m_pinging && std::chrono::steady_clock::now() < next)
				std::this_thread::sleep_for(std::chrono::milliseconds(100));
			std::vector<Link*> links;
			{
				std::lock_guard lock(m_mutex);
				for (auto& link : m_links)
					links.push_back(link.get());
				for (auto& link : m_newcomers)
					links.push_back(link.get());
			}
			for (Link* link : links)
				if (link->alive && !link->send(kPing, {}))
					lose(*link);
		}
	}

	void Net::produceLoop()
	{
		auto next = std::chrono::steady_clock::now();
		while (m_running)
		{
			next += kFrameTime;
			std::this_thread::sleep_until(next);
			if (std::chrono::steady_clock::now() > next + kFrameTime * 10)
				next = std::chrono::steady_clock::now(); // (a long stall: no burst after it)
			Frame f;
			{
				if (m_paused || m_userPause >= 0)
					continue;
				std::lock_guard lock(m_mutex);
				uint32_t slowest = m_executed;
				for (const auto& link : m_links)
					if (link->alive)
						slowest = std::min<uint32_t>(slowest, link->acked);
				if (m_nextFrame >= slowest + kMaxLead)
					continue;
				f.number = m_nextFrame++;
				f.commands.swap(m_pending);
			}
			Bytes b;
			put32(b, f.number);
			put32(b, uint32_t(f.commands.size()));
			for (const Bytes& c : f.commands)
			{
				put32(b, uint32_t(c.size()));
				b.insert(b.end(), c.begin(), c.end());
			}
			broadcast(kFrame, b);
			deliver(std::move(f));
		}
	}

	void Net::broadcast(uint8_t type, const Bytes& payload)
	{
		for (auto& link : m_links)
			if (link->alive && !link->send(type, payload))
				lose(*link);
	}

	void Net::deliver(Frame frame)
	{
		std::lock_guard lock(m_mutex);
		m_frames.push_back(std::move(frame));
	}

	void Net::submit(Bytes command)
	{
		if (m_host)
		{
			std::lock_guard lock(m_mutex);
			m_pending.push_back(std::move(command));
		}
		else if (!m_links.empty())
			m_links.front()->send(kSubmit, command);
	}

	bool Net::takeFrame(Frame& frame)
	{
		std::lock_guard lock(m_mutex);
		if (m_frames.empty())
			return false;
		frame = std::move(m_frames.front());
		m_frames.pop_front();
		return true;
	}

	// A player may have run a frame before the host has: their checksum waits for the host's.
	void Net::compareChecksums()
	{
		std::erase_if(m_theirs, [&](const Theirs& t) {
			for (const auto& [frame, mine] : m_checksums)
			{
				if (frame != t.frame)
					continue;
				if (mine == t.checksum)
					++m_matched;
				else if (m_problem.empty())
				{
					m_problem = std::format("out of sync at frame {}", frame);
					std::printf("  multiplayer: player %d is out of sync at frame %u (%08X, the host %08X)\n", t.seat, frame,
						unsigned(t.checksum), unsigned(mine));
				}
				return true;
			}
			return t.frame < m_executed; // (run already, and no check of the host's: nothing to wait for)
		});
		if (m_theirs.size() > 256) // (more than any players can have waiting)
			m_theirs.clear();
	}

	void Net::executed(uint32_t frame, int checksum)
	{
		const bool has = frame % kChecksumEvery == 0;
		{
			std::lock_guard lock(m_mutex);
			m_executed = frame + 1;
			if (m_host && has)
			{
				m_checksums.push_back({ frame, checksum });
				if (m_checksums.size() > 64)
					m_checksums.erase(m_checksums.begin());
				compareChecksums();
			}
		}
		if (!m_host && !m_links.empty())
		{
			Bytes b;
			put32(b, frame);
			put32(b, uint32_t(checksum));
			put32(b, has ? 1 : 0);
			m_links.front()->send(kAck, b);
		}
	}

	void Net::notify(Notice what, const std::vector<int>& seats)
	{
		Bytes b;
		put32(b, uint32_t(what));
		put32(b, uint32_t(seats.size()));
		for (const int seat : seats)
			put32(b, uint32_t(seat));
		broadcast(kNotice, b);
		// (those who came to take over an AI hear it too: a Rehost is their way in)
		std::vector<Link*> newcomers;
		{
			std::lock_guard lock(m_mutex);
			for (auto& link : m_newcomers)
				newcomers.push_back(link.get());
		}
		for (Link* link : newcomers)
			if (link->alive && !link->send(kNotice, b))
				lose(*link);
	}

	std::optional<Net::Told> Net::takeNotice()
	{
		std::lock_guard lock(m_mutex);
		if (m_notices.empty())
			return std::nullopt;
		Told told = std::move(m_notices.front());
		m_notices.pop_front();
		return told;
	}

	bool Net::pollReturning()
	{
		if (!m_host || m_listener == ~uintptr_t(0))
			return false;
		fd_set ready;
		FD_ZERO(&ready);
		FD_SET(SOCKET(m_listener), &ready);
		timeval wait{ 0, 0 };
		if (::select(int(m_listener) + 1, &ready, nullptr, nullptr, &wait) <= 0)
			return false;
		const SOCKET s = ::accept(SOCKET(m_listener), nullptr, nullptr);
		if (s == INVALID_SOCKET)
			return false;
		prepare(s);
		auto link = std::make_unique<Link>();
		link->socket = s;
		uint8_t type = 0;
		Bytes payload;
		if (!link->receive(type, payload) || type != kHello)
		{
			closesocket(s);
			return false;
		}
		if (!passwordOk(payload))
		{
			std::printf("  multiplayer: a player came with a wrong password, and goes again\n");
			Bytes why;
			put32(why, uint32_t(kByeWrongPassword));
			link->send(kBye, why);
			std::lock_guard lock(m_mutex);
			m_gone.push_back(std::move(link));
			return false;
		}
		std::printf("  multiplayer: a player has come to the game again\n");
		// (kept with the others: it is told what the host does next)
		std::lock_guard lock(m_mutex);
		m_links.push_back(std::move(link));
		return true;
	}

	void Net::togglePause(int seat)
	{
		const bool pause = m_userPause < 0;
		m_userPause = pause ? seat : -1;
		std::printf("  multiplayer: %s by seat %d\n", pause ? "paused" : "resumed", seat);
		notify(pause ? Notice::Paused : Notice::Resumed, { seat });
	}

	void Net::requestPause(int seat)
	{
		if (!m_active)
			return;
		if (m_host)
		{
			togglePause(seat);
			return;
		}
		Bytes b;
		put32(b, uint32_t(seat));
		std::lock_guard lock(m_mutex);
		if (!m_links.empty() && m_links.front()->alive)
			m_links.front()->send(kPause, b);
	}

	void Net::retire()
	{
		if (!m_active || m_host)
			return;
		std::lock_guard lock(m_mutex);
		if (!m_links.empty() && m_links.front()->alive)
			m_links.front()->send(kRetire, {});
	}

	std::vector<int> Net::takeRetiredSeats()
	{
		std::lock_guard lock(m_mutex);
		return std::exchange(m_retiredSeats, {});
	}

	std::vector<int> Net::takeLostSeats()
	{
		std::lock_guard lock(m_mutex);
		return std::exchange(m_lostSeats, {});
	}

	std::string Net::status() const
	{
		std::lock_guard lock(m_mutex);
		if (!m_problem.empty())
			return "multiplayer: " + m_problem;
		size_t alive = 0;
		for (const auto& link : m_links)
			alive += link->alive ? 1 : 0;
		return m_host ? std::format("multiplayer host, {} other player{}, {} checks in sync", alive, alive == 1 ? "" : "s", m_matched)
					  : std::string("multiplayer");
	}
}
