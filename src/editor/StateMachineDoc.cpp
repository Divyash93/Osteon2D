// Document side of the state machine: writing it next to an exported skeleton.
#include "Document.h"
#include "Util.h"

namespace osteon {

std::string Document::exportStateMachine(const std::string& skeletonPath) const {
    if (stateMachine.states.empty()) return {};
    const std::string path = stripExtension(skeletonPath) + ".states.json";
    if (!writeTextFile(path, writeStateMachine(stateMachine, true, true))) return {};
    return path;
}

} // namespace osteon
