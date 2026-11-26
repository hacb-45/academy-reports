#pragma once

#include <chrono>

namespace academy {

// PORT: a source of "the current time", abstracted so services don't call
// std::chrono::system_clock::now() directly. Injecting the clock is what makes
// compilation (and tests) DETERMINISTIC (NFR-04): a test passes a FixedClock,
// production passes a SystemClock.
//
// Why a virtual interface and not a C++20 `concept`?
//   A concept version would read:
//       template <class T>
//       concept Clock = requires(const T c) {
//         { c.now() } -> std::convertible_to<std::chrono::system_clock::time_point>;
//       };
//   That is *compile-time* polymorphism: no vtable, fully inlinable, but every
//   service taking a Clock becomes a TEMPLATE (header-bound) and you cannot pick
//   the implementation at runtime. For an I/O seam we mock in tests, the runtime
//   interface below is the better trade: hold an `IClock&`, swap the concrete
//   type freely, keep the service a normal class in a .cpp.
class IClock {
 public:
  IClock() = default;
  virtual ~IClock() = default;

  // An interface is referenced polymorphically, never copied/sliced:
  // delete copy and move so a derived object can't be sliced into a base.
  IClock(const IClock&) = delete;
  IClock& operator=(const IClock&) = delete;
  IClock(IClock&&) = delete;
  IClock& operator=(IClock&&) = delete;

  // The one operation: the current instant. `const` -- asking the time doesn't
  // mutate the clock. Pure virtual (`= 0`): this class cannot be instantiated.
  [[nodiscard]] virtual std::chrono::system_clock::time_point now() const = 0;
};

// Production adapter: the real wall clock.
class SystemClock final : public IClock {
 public:
  [[nodiscard]] std::chrono::system_clock::time_point now() const override;
};

}  // namespace academy
