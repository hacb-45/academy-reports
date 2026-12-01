#pragma once

#include <httplib.h>

namespace academy {

class SynchronizedApp;  // forward declaration -- we only hold a reference

namespace gui {

// Thin localhost HTTP adapter over the thread-safe SynchronizedApp (M7). httplib
// serves each request on its own worker thread; all of them call through `app_`,
// whose single mutex serializes DB access. Routes contain NO business logic --
// they translate HTTP <-> service calls and nothing more (GR-10).
class HttpServer {
 public:
  explicit HttpServer(SynchronizedApp& app);

  // Bind to 127.0.0.1 ONLY (GR-01: never off-loopback). `port` 0 picks a free
  // port. Returns the actual port; throws std::runtime_error if the bind fails.
  // Does not block.
  [[nodiscard]] int bind(int port);

  void listen();          // blocks, serving requests, until stop()
  void stop();            // make listen() return (safe to call from any thread)
  void waitUntilReady();  // block until the server is accepting connections

 private:
  void registerRoutes();

  SynchronizedApp& app_;
  httplib::Server server_;
};

}  // namespace gui
}  // namespace academy
