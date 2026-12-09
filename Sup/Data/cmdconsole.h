#pragma once

// CMD Injector's console as text, for running commands from the app (дизайн
// фона §7: installing supd from the phone itself). What the channel is - a
// telnet server, a console scraper, cmd.exe - and what that costs was learnt
// by WhatsAppUWP's ConsoleSession; the shape here follows it:
//
// - Telnet: every option is refused (DO -> WONT, WILL -> DONT); the server
//   waits for those answers before it talks. Subnegotiation is dropped.
// - The scraper paints with VT escapes; they are dropped, even one cut across
//   two reads.
// - Nothing says a command has finished, so cmd says it: a command goes
//   between "echo SUPB<n>_%ERRORLEVEL%_" and "echo SUPE<n>_%ERRORLEVEL%_".
//   cmd expands %ERRORLEVEL% when it runs the line, so the end marker carries
//   the command's exit code - and the echo of a marker line, which shows
//   %ERRORLEVEL% literally, can never be taken for the marker.
//
// Proven on a Lumia 930 by SupPipeLab first. Plain C++11, no WinRT, UI thread
// only (no lock); the socket is Services/Injector.h.

#include <stddef.h>

#include <string>
#include <vector>

namespace sup { namespace data {

class TelnetText
{
public:
    TelnetText();
    // The readable text of bytes onto *text, the answers the server must get onto *replies.
    void feed(const std::string &bytes, std::string *text, std::string *replies);

private:
    int _state;            // telnet: data, IAC, IAC+verb, subnegotiation, SB+IAC
    unsigned char _verb;
    int _esc;              // VT: none, ESC, CSI, OSC
};

// "echo SUP<kind><n>_%ERRORLEVEL%_"
std::string markerLine(const char *kind, int n);
// The marker "SUP<kind><n>_<digits>_" at or after from: its code and span.
bool findMarker(const std::string &text, const char *kind, int n, size_t from, int *code, size_t *at, size_t *end);
// text[from, to) without the lines that echo a marker (they hold %ERRORLEVEL%).
std::string outputBetween(const std::string &text, size_t from, size_t to);

struct Command
{
    std::string line;  // ASCII: the console's code page is unknown
    bool check;        // a failure stops the run (md of a folder that exists may fail)
    int tries;         // >1: typed again after a failure (copy over a supd still stopping)
};

struct Finished
{
    std::string line;
    int code;
    std::string output;  // cmd's echo of the line included: the user sees what ran
};

// Types commands into the console one line at a time, as WhatsAppUWP learnt it
// must: the device console keeps ~80 bytes typed ahead while cmd is busy and
// drops the rest, but a line typed alone at a prompt is read whole. So: the
// begin marker (asked again each tick until the console first answers - it is
// not ready when the connection opens), on its answer the command alone, a
// tick later the end marker (short, fits the type-ahead), on its answer the
// next command. The caller ticks every kTickMs and feeds all the text so far.
class CommandRun
{
public:
    enum State { Running, Done, Failed };
    static const int kTickMs = 500;

    explicit CommandRun(const std::vector<Command> &commands);
    // Lines to type now (without CRLF).
    std::vector<std::string> onText(const std::string &text);
    std::vector<std::string> onTick();

    State state() const { return _state; }
    const std::vector<Finished> &finished() const { return _finished; }
    const std::string &failure() const { return _failure; }

private:
    enum Phase { Begin, Typed, End };
    void fail(const std::string &why);

    std::vector<Command> _commands;
    size_t _step;
    int _triesLeft;
    int _n;            // the marker number: a new one per typing, so a late marker never matches
    Phase _phase;
    bool _beginSent;
    bool _ready;       // the console has answered once
    int _ticks;        // in this phase
    size_t _from;      // text before this is the earlier commands'
    size_t _bodyFrom;  // after the begin marker
    State _state;
    std::vector<Finished> _finished;
    std::string _failure;
};

}} // namespace sup::data
