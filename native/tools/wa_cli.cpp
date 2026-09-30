// wa_cli: drives WaCore.dll through its C API from a console, the way the
// app does - for checking the core on a PC without a phone.
//
//   wa_cli [--data DIR] [--seconds N] [--pair PHONE] [--proxy HOST:PORT]
//          [--tls auto|lovit|mbed] [--chats] [--send JID TEXT] [--full]
//   wa_cli --encode IN.wav OUT.ogg     voice note encoder check
//
// The proxy defaults to HTTPS_PROXY. Events are printed as they come; a QR
// code is drawn in the terminal.
#include <windows.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>

#include "wa_core.h"

namespace {

void printQr(const std::string& text) {
  int n = 0;
  unsigned char* m = wa_qr_encode(text.c_str(), &n);
  if (!m) return;
  auto dark = [&](int x, int y) { return x >= 0 && y >= 0 && x < n && y < n && m[y * n + x]; };
  for (int y = -2; y < n + 2; y += 2) {
    std::string line;
    for (int x = -2; x < n + 2; ++x) {
      const bool t = dark(x, y), b = dark(x, y + 1);
      line += t && b ? "\xE2\x96\x88" : t ? "\xE2\x96\x80" : b ? "\xE2\x96\x84" : " ";
    }
    std::printf("%s\n", line.c_str());
  }
  wa_free(m);
}

std::string take(char* p) {
  if (!p) return std::string("ERROR: ") + wa_last_error();
  std::string s(p);
  wa_free(p);
  return s;
}

std::string field(const std::string& json, const char* key) {
  const std::string k = std::string("\"") + key + "\":\"";
  const size_t i = json.find(k);
  if (i == std::string::npos) return {};
  const size_t start = i + k.size();
  return json.substr(start, json.find('"', start) - start);
}

}  // namespace

int main(int argc, char** argv) {
  SetConsoleOutputCP(CP_UTF8);
  std::string data, pair, proxy, tls = "auto", sendTo, sendText;
  int seconds = 60;
  bool chats = false, full = false;
  if (const char* p = std::getenv("HTTPS_PROXY")) proxy = p;
  for (int i = 1; i < argc; i++) {
    const std::string a = argv[i];
    if (a == "--data" && i + 1 < argc) data = argv[++i];
    else if (a == "--seconds" && i + 1 < argc) seconds = std::atoi(argv[++i]);
    else if (a == "--pair" && i + 1 < argc) pair = argv[++i];
    else if (a == "--proxy" && i + 1 < argc) proxy = argv[++i];
    else if (a == "--tls" && i + 1 < argc) tls = argv[++i];
    else if (a == "--chats") chats = true;
    else if (a == "--full") full = true;
    else if (a == "--encode" && i + 2 < argc) {
      int len = 0;
      char* r = wa_voice_encode(argv[i + 1], argv[i + 2], &len);
      if (!r) {
        std::printf("encode failed: %s\n", wa_last_error());
        return 1;
      }
      std::printf("%s\n", std::string(r, len).c_str());
      wa_free(r);
      return 0;
    }
    else if (a == "--send" && i + 2 < argc) {
      sendTo = argv[++i];
      sendText = argv[++i];
    }
  }
  if (data.empty()) {
    char tmp[MAX_PATH];
    GetTempPathA(MAX_PATH, tmp);
    data = std::string(tmp) + "wa_cli";
  }

  // "http://127.0.0.1:2080" -> host, port
  if (!proxy.empty() && proxy != "none") {
    std::string p = proxy;
    if (p.rfind("http://", 0) == 0) p = p.substr(7);
    if (!p.empty() && p.back() == '/') p.pop_back();
    const size_t colon = p.rfind(':');
    if (colon != std::string::npos) {
      wa_set_proxy(p.substr(0, colon).c_str(), std::atoi(p.c_str() + colon + 1), nullptr, nullptr);
      std::printf("proxy: %s\n", p.c_str());
    }
  }
  wa_set_tls_backend(tls == "lovit" ? 1 : tls == "mbed" ? 2 : 0);
  std::printf("core: %s, data: %s\n", wa_version(), data.c_str());

  const std::string options = std::string(R"({"browser":["Windows Phone","Edge"],"logLevel":"info","syncFullHistory":)") +
                              (full ? "true}" : "false}");
  wa_client* c = wa_client_create(data.c_str(), options.c_str());
  if (!c) {
    std::printf("create failed: %s\n", wa_last_error());
    return 1;
  }
  std::printf("registered: %d\n", wa_client_is_registered(c));
  wa_client_start(c);

  bool pairRequested = false, sent = false;
  const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
  while (std::chrono::steady_clock::now() < until) {
    int len = 0;
    char* e = wa_next_event(c, 500, &len);
    if (!e) continue;
    const std::string ev(e, len);
    wa_free(e);
    const std::string type = field(ev, "type");
    if (type == "qr") {
      if (!pair.empty()) {
        if (!pairRequested) {
          pairRequested = true;
          std::printf("pairing code: %s\n", take(wa_request_pairing_code(c, pair.c_str(), &len)).c_str());
        }
      } else {
        std::printf("\nQR (WhatsApp > Linked devices > Link a device):\n");
        printQr(field(ev, "code"));
      }
      continue;
    }
    if (type == "log" && ev.find("\"level\":\"info\"") != std::string::npos && ev.size() > 400) continue;
    std::printf("%.600s\n", ev.c_str());
    if (type == "state" && field(ev, "state") == "open") {
      std::printf("network: %s\n", take(wa_network_info(&len)).c_str());
      if (chats) std::printf("chats: %.3000s\n", take(wa_get_chats(c, "{\"limit\":20}", &len)).c_str());
      if (!sendTo.empty() && !sent) {
        sent = true;
        const std::string req = "{\"chat\":\"" + sendTo + "\",\"text\":\"" + sendText + "\"}";
        std::printf("send: %s\n", take(wa_send_text(c, req.c_str(), &len)).c_str());
      }
    }
  }
  int len = 0;
  std::printf("network: %s\n", take(wa_network_info(&len)).c_str());
  wa_client_stop(c);
  wa_client_destroy(c);
  return 0;
}
