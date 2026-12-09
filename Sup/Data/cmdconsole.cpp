#include "Data/cmdconsole.h"

#include <cstdlib>

namespace sup { namespace data {

namespace {

enum { Data, Iac, Verb, Sub, SubIac };
enum { NoEsc, Esc, Csi, Osc };

const unsigned char IAC = 255, DONT = 254, DO_ = 253, WONT = 252, WILL = 251, SB = 250, SE = 240;

} // namespace

TelnetText::TelnetText() : _state(Data), _verb(0), _esc(NoEsc) {}

void TelnetText::feed(const std::string &bytes, std::string *text, std::string *replies)
{
    for (size_t i = 0; i < bytes.size(); ++i) {
        const unsigned char b = static_cast<unsigned char>(bytes[i]);
        switch (_state) {
        case Iac:
            if (b == IAC) {
                _state = Data;
                break;              // an escaped 0xFF: data, below
            }
            if (b == DO_ || b == DONT || b == WILL || b == WONT) {
                _verb = b;
                _state = Verb;
            } else {
                _state = b == SB ? Sub : Data;
            }
            continue;
        case Verb:
            if (_verb == DO_) {
                replies->push_back(static_cast<char>(IAC));
                replies->push_back(static_cast<char>(WONT));
                replies->push_back(static_cast<char>(b));
            } else if (_verb == WILL) {
                replies->push_back(static_cast<char>(IAC));
                replies->push_back(static_cast<char>(DONT));
                replies->push_back(static_cast<char>(b));
            }
            _state = Data;
            continue;
        case Sub:
            if (b == IAC) _state = SubIac;
            continue;
        case SubIac:
            _state = b == SE ? Data : Sub;
            continue;
        default:
            if (b == IAC) {
                _state = Iac;
                continue;
            }
            break;
        }
        // Data: VT escapes out, the rest is text.
        switch (_esc) {
        case Esc:
            _esc = b == '[' ? Csi : b == ']' ? Osc : NoEsc;  // ESC x: a two-byte one, gone
            continue;
        case Csi:
            if (b >= 0x40 && b <= 0x7e) _esc = NoEsc;          // the final byte
            continue;
        case Osc:
            if (b == 7) _esc = NoEsc;                          // BEL ends it
            continue;
        default:
            if (b == 0x1b) {
                _esc = Esc;
                continue;
            }
            if (b != 0 && b != 7) text->push_back(static_cast<char>(b));
        }
    }
}

std::string markerLine(const char *kind, int n)
{
    return std::string("echo SUP") + kind + std::to_string(n) + "_%ERRORLEVEL%_";
}

bool findMarker(const std::string &text, const char *kind, int n, size_t from, int *code, size_t *at, size_t *end)
{
    const std::string head = std::string("SUP") + kind + std::to_string(n) + "_";
    for (size_t p = text.find(head, from); p != std::string::npos; p = text.find(head, p + 1)) {
        size_t q = p + head.size();
        size_t digits = q;
        while (q < text.size() && text[q] >= '0' && text[q] <= '9') ++q;
        if (q == digits || q >= text.size() || text[q] != '_') continue;   // the echo: %ERRORLEVEL%
        *code = std::atoi(text.substr(digits, q - digits).c_str());
        *at = p;
        *end = q + 1;
        return true;
    }
    return false;
}

std::string outputBetween(const std::string &text, size_t from, size_t to)
{
    std::string out;
    size_t b = from;
    while (b < to) {
        size_t e = text.find('\n', b);
        if (e == std::string::npos || e > to) e = to;
        const std::string line = text.substr(b, e - b);
        if (line.find("%ERRORLEVEL%") == std::string::npos) out += line + "\n";
        b = e + 1;
    }
    return out;
}

namespace {

const int kProbeTicks = 20;   // 10 s for the console to answer at all
const int kStepTicks = 240;   // 2 min for one command

} // namespace

CommandRun::CommandRun(const std::vector<Command> &commands)
    : _commands(commands), _step(0), _triesLeft(commands.empty() ? 0 : commands[0].tries), _n(1),
      _phase(Begin), _beginSent(false), _ready(false), _ticks(0), _from(0), _bodyFrom(0),
      _state(commands.empty() ? Done : Running)
{
}

void CommandRun::fail(const std::string &why)
{
    _state = Failed;
    _failure = why;
}

std::vector<std::string> CommandRun::onText(const std::string &text)
{
    std::vector<std::string> out;
    if (_state != Running) return out;
    int code = 0;
    size_t at = 0, end = 0;
    if (_phase == Begin && _beginSent && findMarker(text, "B", _n, _from, &code, &at, &end)) {
        _ready = true;
        _bodyFrom = end;
        _phase = Typed;
        _ticks = 0;
        out.push_back(_commands[_step].line);
    } else if (_phase == End && findMarker(text, "E", _n, _bodyFrom, &code, &at, &end)) {
        const Command &c = _commands[_step];
        Finished f;
        f.line = c.line;
        f.code = code;
        f.output = outputBetween(text, _bodyFrom, at);
        _finished.push_back(f);
        _from = end;
        ++_n;
        _phase = Begin;
        _beginSent = false;
        _ticks = 0;
        if (code != 0 && c.check) {
            if (--_triesLeft <= 0) fail(c.line + ": code " + std::to_string(code));
            return out;  // the retry is typed on the next tick, a pause for what holds the file
        }
        if (++_step == _commands.size()) {
            _state = Done;
            return out;
        }
        _triesLeft = _commands[_step].tries;
        _beginSent = true;
        out.push_back(markerLine("B", _n));
    }
    return out;
}

std::vector<std::string> CommandRun::onTick()
{
    std::vector<std::string> out;
    if (_state != Running) return out;
    ++_ticks;
    if (_phase == Begin && (!_beginSent || !_ready)) {
        if (!_ready && _ticks > kProbeTicks) {
            fail("the console did not answer");
            return out;
        }
        _beginSent = true;
        out.push_back(markerLine("B", _n));
    } else if (_phase == Typed) {
        _phase = End;
        out.push_back(markerLine("E", _n));
    } else if (_ticks > kStepTicks) {
        fail(_commands[_step].line + ": no answer");
    }
    return out;
}

}} // namespace sup::data
