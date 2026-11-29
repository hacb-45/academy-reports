#pragma once

#include <span>
#include <string_view>

namespace academy::cli {

// Run ONE CLI invocation. `args` are the arguments AFTER the program name
// (so args[0] is the command, e.g. "init"). Returns the process exit code,
// per the 0/1/2/3 contract (NFR-09):
//   0  success
//   1  validation failure (some rows were rejected)
//   2  runtime error (an exception escaped a command)
//   3  usage error (unknown command, missing/invalid argument)
[[nodiscard]] int runCli(std::span<const std::string_view> args);

}  // namespace academy::cli
