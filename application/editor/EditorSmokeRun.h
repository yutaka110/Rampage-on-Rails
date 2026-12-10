#pragma once

#include <cstdint>

namespace editor {

using EditorSmokeExternalStep = std::int32_t (*)();

std::int32_t RunEditorSmokeRun(EditorSmokeExternalStep effectAuthoringSmoke);

} // namespace editor
