#include <span>
#include <string_view>
#include <vector>

#include "cli/cli.h"

int main(int argc, char* argv[]) {
  // Adapt the C-style argv into string_views and hand everything after the
  // program name to the (testable) CLI. main stays trivial: all behaviour and
  // the exit-code contract live in runCli.
  const std::span<char*> raw(argv, static_cast<std::size_t>(argc));

  std::vector<std::string_view> args;
  args.reserve(raw.empty() ? 0 : raw.size() - 1);
  for (std::size_t i = 1; i < raw.size(); ++i) {
    args.emplace_back(raw[i]);
  }

  return academy::cli::runCli(args);
}
