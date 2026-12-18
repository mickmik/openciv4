#pragma once

// Multiplayer over TCP, as a lockstep: every player's orders (the game core's messages, the
// talks' events and deals, the players' options) go to the host, which puts them in numbered
// frames and sends each frame to everyone, itself included. Every game runs the orders of a
// frame and then one game update, so all of them stay the same game; now and then each one
// tells the host its checksum of the game, and the host compares them.
//
// Joining is loading the host's save: the host sends the file it loaded, each player loads it,
// and then all of them make the same players human (setupGame).

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace oc4::host
{
	class Net
	{
	public:
		using Bytes = std::vector<std::byte>;

		struct Frame
		{
			uint32_t number = 0;
			std::vector<Bytes> commands;
		};

		// What a player who joins gets: the seat, the human seats, the game.
		struct Welcome
		{
			int seat = -1;
			std::vector<int> humans;
			Bytes save;
		};

		// What the host tells the players of the game itself, outside the frames.
		enum class Notice : uint32_t
		{
			Waiting = 1, // the game stands still: these seats' players are gone, and awaited
			Retired = 2, // these seats are the AI's from now on, the game goes on
			HostQuit = 3, // the host saved the game and ended it
			Rehost = 4,  // the host starts the game again from a save: join it again
			Paused = 5,  // a player paused the game (its seat): no frames until one resumes it
			Resumed = 6, // the game goes on
		};
		struct Told
		{
			Notice what = Notice::Waiting;
			std::vector<int> seats;
		};

		static Net& get();

		// What this game is played with (a mod and its version: the others must play with the
		// same), as one text; the host says it to each player who comes, a player to the host.
		void setGame(std::string game) { m_game = std::move(game); }
		const std::string& game() const { return m_game; }
		// The waiting room before a new game, as the original's staging room: each seat (0 the
		// host's), whether its player is there, and what it chose: its leader and civilization
		// (LEADER_..., CIVILIZATION_...; empty: at random), its team (-1: its own), its difficulty
		// (HANDICAP_...; empty: the game's), whether it is ready. Mine: this player's seat. And the
		// host's settings, said (summary), and what the players said there (chat, the last lines).
		struct LobbyPick
		{
			std::string leader, civilization;
			int team = -1;
			std::string handicap;
			bool ready = false;
			bool operator==(const LobbyPick&) const = default;
		};
		struct LobbySeat
		{
			int seat = -1;
			bool here = false;
			LobbyPick pick;
		};
		struct Lobby
		{
			int mine = -1;
			std::vector<LobbySeat> seats;
			std::string summary;           // (UTF-8)
			std::vector<std::string> chat; // (UTF-8: the seat (0 the host), \x1f, the line)
			int players = 0;               // (the game's players, the AI's too: as many teams to choose from)
			int edits = 0;                 // (how many times the host changed the game in the room)
		};
		// The host, listening already: the room for this many players in all, the host's choice
		// first; then, each frame, lobbyFrame takes who comes and goes and what they choose, and
		// tells them (true when something changed); launchLobby tells them to join again for their
		// seats (Notice::Rehost: the game is made, then hosted from its save) and closes it.
		void openLobby(int humans, int players, LobbyPick host, std::string summary);
		bool lobbyFrame();
		// The host changed the game in the room, as in the original's staging room: its players
		// and its summary again, and nobody is ready any more (each player chooses again).
		void changeLobby(int players, std::string summary);
		void launchLobby();
		// Either: this player's choice (a player's goes to the host). The room as it is now (a
		// player's: as the host last told; none without a room, or before it is told).
		void pickInLobby(LobbyPick pick);
		void sayInLobby(const std::string& line); // (UTF-8)
		std::optional<Lobby> lobby() const;

		// The game's password, as the original's (empty: none): the host's asks it of each player
		// who comes, a player's says it to the host. A player with another one is sent away, and
		// awaitWelcome throws "multiplayer: wrong password".
		void setPassword(std::string password) { m_password = std::move(password); }
		const std::string& password() const { return m_password; }
		// The host, in the waiting room before a new game: sends this seat's player away, as the
		// original's staging room (the seat is free again). Its awaitWelcome throws "multiplayer: kicked".
		void kick(int seat);

		// Take over AI (MPOPTION_TAKEOVER_AI), as the original's: a player can join a game under way
		// in an AI civilization's seat. The host: acceptNewcomer, each frame, takes a player who
		// comes (allowed: the option is on; otherwise it is sent away, awaitWelcome throwing
		// "multiplayer: in progress"); offerSeats tells the newcomers the AI's seats they may take
		// (each with its leader and civilization, UTF-8); takeTakeover a seat one of them chose (the
		// host then makes it human and starts the game again from a save: Notice::Rehost, which the
		// newcomers hear too). A player who joins: takeoverSeats, the seats offered (none before
		// they are); chooseTakeover sends its choice, which takeoverSeat keeps for the join again.
		bool acceptNewcomer(bool allowed);
		void offerSeats(const std::vector<std::pair<int, std::string>>& seats);
		std::optional<int> takeTakeover();
		std::optional<std::vector<std::pair<int, std::string>>> takeoverSeats() const;
		void chooseTakeover(int seat);
		int takeoverSeat() const { return m_takeoverSeat; }

		// Thrown by awaitWelcome when the host plays with another (what it plays with: what()).
		struct OtherGame : std::runtime_error
		{
			explicit OtherGame(const std::string& game) : std::runtime_error(game) {}
		};

		bool active() const { return m_active; }
		bool isHost() const { return m_host; }

		// The host: the port, then the others as they come (meanwhile `waiting` now and then, with
		// how many have come; it says false to give up), then their seats and the game.
		void listen(uint16_t port);
		void acceptPlayers(int count, const std::function<bool(int)>& waiting = {});
		void welcome(const std::vector<int>& seats, const std::vector<int>& humans, const Bytes& save);
		// A player who joins: the host's address ("name:port") and the seat it had in this game
		// before, if any (it gets it again when it is free), then the host's answer (blocking;
		// "multiplayer: rehost" thrown when the host starts the game again instead: join again;
		// OtherGame when the host plays with another game than this one).
		void join(const std::string& address, int wantedSeat = -1);
		Welcome awaitWelcome();
		// The frames begin (the host makes them from now on).
		void start();
		// The others are gone (the host left, or this game ends): no more frames.
		void stop();
		// Gives up a join under way or a welcome waited for, from another thread: join or
		// awaitWelcome then throws at once.
		void cancelJoin();

		// An order of this player: to the host, for the next frame.
		void submit(Bytes command);
		// The game's next frame, when there is one (the game thread).
		bool takeFrame(Frame& frame);
		// A frame done; every kChecksumEvery-th with the game's checksum. (An odd number: the
		// checksum looks at one of four parts of the game, by the turn slice, which goes up by one
		// a frame. An even one would meet the same one or two parts each time.)
		static constexpr uint32_t kChecksumEvery = 31;
		static_assert(kChecksumEvery % 2 == 1);
		void executed(uint32_t frame, int checksum);
		// While a frame's orders run: the game core's own messages then are every game's.
		bool inFrame() const { return m_inFrame; }
		void setInFrame(bool in) { m_inFrame = in; }

		// The host: players whose link broke (the game is the host's to pause, or to give their
		// seats to the AI in a frame of their own).
		std::vector<int> takeLostSeats();
		// The host: no frames while paused (every game stands still, the links kept alive).
		void setPaused(bool paused) { m_paused = paused; }
		bool paused() const { return m_paused; }
		// The host, while a player is awaited: true once a player has come to the port again.
		bool pollReturning();
		// The host: tells every player; a player: what the host told, oldest first.
		void notify(Notice what, const std::vector<int>& seats = {});
		std::optional<Told> takeNotice();
		// The Pause key, any player's: the game paused (by it) or, paused, resumed; who paused it
		// (-1 none: the game core's pause player, which the interface shows).
		void requestPause(int seat);
		int userPause() const { return m_userPause; }
		// A player who retires (the game's Retire): the host hears it before the link goes, and its
		// seat is the AI's at once, nobody waiting for it (takeRetiredSeats, the host's).
		void retire();
		std::vector<int> takeRetiredSeats();
		// For the window's caption: the players, a game out of sync, a lost host.
		std::string status() const;

	private:
		struct Link;
		Net() = default;
		// The host: a player who came (its hello read, the host's game told); none when it is not
		// one (no hello, another game: kept aside in m_gone).
		std::unique_ptr<Link> greet(uintptr_t socket);
		void readLoop(Link& link);
		void produceLoop();
		void broadcast(uint8_t type, const Bytes& payload);
		void deliver(Frame frame);
		void lose(Link& link);
		void startPinging();
		void pingLoop();
		void compareChecksums(); // (the host, m_mutex held)

		std::atomic<bool> m_active = false, m_host = false, m_running = false, m_inFrame = false;
		uintptr_t m_listener = ~uintptr_t(0);
		std::vector<std::unique_ptr<Link>> m_links; // the host's: one per other player; a player's: the host
		std::vector<std::unique_ptr<Link>> m_gone;  // the host's: players who left before the game began
		std::thread m_producer;
		std::thread m_pinger;                    // every link told "still here" each second
		std::atomic<bool> m_pinging = false;
		std::atomic<bool> m_cancelJoin = false;
		std::atomic<bool> m_paused = false;
		std::deque<Told> m_notices;              // a player's: what the host told, not taken yet
		bool m_rehost = false;                   // a player's: told to join again while it waited for the welcome

		mutable std::mutex m_mutex;
		std::vector<Bytes> m_pending;            // the host's: orders for the next frame
		std::deque<Frame> m_frames;              // frames to run
		uint32_t m_nextFrame = 0;                // the host's: the next frame's number
		uint32_t m_executed = 0;                 // frames this game has run
		std::vector<std::pair<uint32_t, int>> m_checksums; // the host's own, by frame
		struct Theirs
		{
			int seat;
			uint32_t frame;
			int checksum;
		};
		std::vector<Theirs> m_theirs;            // the host's: the players' not yet compared
		std::vector<int> m_lostSeats;
		std::string m_problem;                   // out of sync, a lost link
		uint32_t m_matched = 0;                  // the host's: checksums that agreed
		std::deque<Welcome> m_welcomes;
		std::string m_game;                      // setGame
		std::string m_password;                  // setPassword
		static constexpr int kByeWrongPassword = 1, kByeKicked = 2, kByeInProgress = 3;
		std::vector<std::unique_ptr<Link>> m_newcomers; // the host's: players who came to a game under way
		std::optional<int> m_takeover;           // the host's: a seat a newcomer chose
		std::optional<std::vector<std::pair<int, std::string>>> m_offered; // a player's: the seats offered
		std::atomic<int> m_takeoverSeat = -1;    // a player's: the seat it chose
		std::atomic<int> m_bye = 0;              // a player's: why the host sent it away
		bool passwordOk(const Bytes& hello) const; // the host's: a player's hello says the game's password
		std::atomic<int> m_userPause = -1;       // requestPause
		std::vector<int> m_retiredSeats;         // the host's: takeRetiredSeats
		void togglePause(int seat);
		std::optional<std::string> m_hostGame;   // a player's: what the host said it plays with
		Lobby m_lobby;                           // the waiting room before a new game
		bool m_lobbyChanged = false;             // the host's: to tell the players
	};
}
