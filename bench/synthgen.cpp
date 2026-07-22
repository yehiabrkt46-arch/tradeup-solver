#include "bench/synthgen.hpp"
#include <stdexcept>
namespace tus {
nlohmann::json synth_snapshot_json(const SynthParams&) {
    throw std::runtime_error("synthgen implemented in Task 12");
}
} // namespace tus
