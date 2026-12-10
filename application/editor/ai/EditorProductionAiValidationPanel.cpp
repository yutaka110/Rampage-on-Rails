#include <cstdint>
#include "EditorProductionAiValidationPanel.h"

#include "EditorProductionAiAuthoringPipeline.h"
#include "EditorProductionAiValidationPipeline.h"
#include "../EditorNotificationCenter.h"

#include "../../../externals/imgui/imgui.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <string>

namespace editor {
namespace {
void Notify(EditorNotificationCenter* center, const std::string& message,
    EditorNotificationSeverity severity = EditorNotificationSeverity::kError) {
    if (center != nullptr) center->Push(severity, "AI Validation", message);
}
} // namespace

void DrawEditorProductionAiValidationPanel(
    const EditorProductionAiValidationPanelContext& context) {
    if (context.validation == nullptr || context.authoring == nullptr) {
        ImGui::TextDisabled("AI validation services are unavailable.");
        return;
    }
    EditorProductionAiValidationPipeline& validation = *context.validation;
    EditorProductionAiAuthoringPipeline& authoring = *context.authoring;
    const auto& recording = authoring.RecordingFrames();

    static std::array<char, 96> sSuiteId{"editor-ai-production"};
    static std::array<char, 96> sScenarioId{"recorded-gameplay"};
    static std::int32_t sFirstSeed = 1;
    static std::int32_t sSeedCount = 3;
    static std::int32_t sRepetitions = 2;
    static std::int32_t sMaximumFrames = 600;
    static bool sRequireAgents = true;
    static bool sFailOnAgentFailure = true;
    static bool sRequireActiveBehaviorCoverage = false;
    static std::int32_t sAgentBudget = 256;
    static std::int32_t sNavigationBudget = 256;
    static std::int32_t sPerceptionBudget = 4096;
    static std::int32_t sCrowdBudget = 4096;
    static std::int32_t sEqsBudget = 16384;
    static float sTimeBudgetMs = 0.0f;
    static std::int32_t sSelectedRun = 0;
    static EditorAiValidationReport sBaseline;
    static bool sHasBaseline = false;
    static EditorAiValidationComparison sComparison;

    ImGui::Text("Recording %u frames  Validation policy %u runs / %u frames per run",
        static_cast<std::uint32_t>(recording.size()), validation.Policy().maximumRuns,
        validation.Policy().maximumFramesPerRun);
    if (recording.empty())
        ImGui::TextColored(ImVec4(1.0f, .65f, .25f, 1.0f),
            "Record an E-16 simulation before running a recording-backed batch.");

    ImGui::SetNextItemWidth(220.0f); ImGui::InputText("Suite ID", sSuiteId.data(), sSuiteId.size());
    ImGui::SetNextItemWidth(220.0f); ImGui::InputText("Scenario ID", sScenarioId.data(), sScenarioId.size());
    ImGui::SetNextItemWidth(100.0f); ImGui::InputInt("First Seed", &sFirstSeed);
    ImGui::SameLine(); ImGui::SetNextItemWidth(90.0f); ImGui::InputInt("Seeds", &sSeedCount);
    ImGui::SameLine(); ImGui::SetNextItemWidth(90.0f); ImGui::InputInt("Repeats", &sRepetitions);
    ImGui::SameLine(); ImGui::SetNextItemWidth(110.0f); ImGui::InputInt("Max Frames", &sMaximumFrames);
    ImGui::Checkbox("Require Agents", &sRequireAgents); ImGui::SameLine();
    ImGui::Checkbox("Fail On Agent Failure", &sFailOnAgentFailure); ImGui::SameLine();
    ImGui::Checkbox("Require Active Behavior Coverage", &sRequireActiveBehaviorCoverage);

    if (ImGui::TreeNodeEx("Performance Budgets", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::SetNextItemWidth(100.0f); ImGui::InputInt("Agents / frame", &sAgentBudget);
        ImGui::SameLine(); ImGui::SetNextItemWidth(100.0f); ImGui::InputInt("Nav queries / frame", &sNavigationBudget);
        ImGui::SetNextItemWidth(100.0f); ImGui::InputInt("Perception / frame", &sPerceptionBudget);
        ImGui::SameLine(); ImGui::SetNextItemWidth(100.0f); ImGui::InputInt("Crowd tests / frame", &sCrowdBudget);
        ImGui::SetNextItemWidth(100.0f); ImGui::InputInt("EQS tests / frame", &sEqsBudget);
        ImGui::SameLine(); ImGui::SetNextItemWidth(100.0f); ImGui::InputFloat("Simulation ms / frame", &sTimeBudgetMs);
        ImGui::TextDisabled("A simulation-time budget of 0 disables timing checks for recording sources.");
        ImGui::TreePop();
    }

    ImGui::BeginDisabled(recording.empty() || !validation.Initialized());
    if (ImGui::Button("Run Headless Batch")) {
        if (validation.HasReport()) { sBaseline = validation.Report(); sHasBaseline = true; }
        EditorAiValidationSuite suite;
        suite.id = sSuiteId.data();
        suite.name = "Editor AI production recording validation";
        EditorAiValidationScenario scenario;
        scenario.id = sScenarioId.data();
        scenario.name = "Recorded gameplay validation";
        scenario.firstSeed = static_cast<uint64_t>((std::max)(0, sFirstSeed));
        scenario.seedCount = static_cast<uint32_t>((std::max)(1, sSeedCount));
        scenario.repetitions = static_cast<uint32_t>((std::max)(1, sRepetitions));
        scenario.maximumFrames = static_cast<uint32_t>((std::max)(1, sMaximumFrames));
        scenario.requireAgents = sRequireAgents;
        scenario.failOnAgentFailure = sFailOnAgentFailure;
        scenario.budget.maximumAgentsPerFrame = static_cast<uint32_t>((std::max)(0, sAgentBudget));
        scenario.budget.maximumNavigationQueriesPerFrame = static_cast<uint32_t>((std::max)(0, sNavigationBudget));
        scenario.budget.maximumPerceivedStimuliPerFrame = static_cast<uint32_t>((std::max)(0, sPerceptionBudget));
        scenario.budget.maximumCrowdNeighborTestsPerFrame = static_cast<uint32_t>((std::max)(0, sCrowdBudget));
        scenario.budget.maximumEqsCandidateTestsPerFrame = static_cast<uint32_t>((std::max)(0, sEqsBudget));
        scenario.budget.maximumSimulationMillisecondsPerFrame = (std::max)(0.0f, sTimeBudgetMs);
        if (sRequireActiveBehaviorCoverage) {
            if (const EditorBehaviorTreeAsset* behavior = authoring.ActiveBehaviorTree())
                for (const auto& node : behavior->nodes) scenario.requiredBehaviorNodes.push_back(node.id);
        }
        suite.scenarios.push_back(std::move(scenario));
        EditorAiRecordingBatchSimulationSource source(recording);
        std::string error;
        if (!validation.RunSuite(suite, source, &error)) Notify(context.notifications, error);
        else {
            sComparison = sHasBaseline ? validation.CompareWith(sBaseline) : EditorAiValidationComparison{};
            sSelectedRun = 0;
            Notify(context.notifications,
                validation.Report().passed ? "AI validation batch passed." : "AI validation batch found failures.",
                validation.Report().passed ? EditorNotificationSeverity::kInfo : EditorNotificationSeverity::kWarning);
        }
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(!validation.HasReport());
    if (ImGui::Button("Export Report + Repro")) {
        std::string error;
        if (!validation.ExportReport("logs/editor_ai_validation", &error)) Notify(context.notifications, error);
        else Notify(context.notifications,
            "AI validation JSON, Markdown, and failure reproduction artifacts exported.",
            EditorNotificationSeverity::kInfo);
    }
    ImGui::EndDisabled();

    if (!validation.HasReport()) return;
    const EditorAiValidationReport& report = validation.Report();
    ImGui::Separator();
    ImGui::TextColored(report.passed ? ImVec4(.35f, .9f, .5f, 1.0f) : ImVec4(1.0f, .4f, .25f, 1.0f),
        "%s  runs %u passed / %u failed  frames %u  fingerprint %016llx",
        report.passed ? "PASSED" : "FAILED", report.passedRuns, report.failedRuns,
        report.totalFrames, static_cast<unsigned long long>(report.deterministicFingerprint));
    if (sComparison.comparable)
        ImGui::Text("Baseline delta: pass %+d fail %+d frames %+lld peak time %+.3f ms%s",
            sComparison.passedRunDelta, sComparison.failedRunDelta,
            static_cast<long long>(sComparison.frameDelta), sComparison.peakSimulationMillisecondsDelta,
            sComparison.regression ? "  REGRESSION" : "");

    sSelectedRun = report.runs.empty() ? 0 : (std::clamp)(sSelectedRun, 0,
        static_cast<std::int32_t>(report.runs.size() - 1));
    if (report.runs.empty()) return;
    const EditorAiValidationRunResult& run = report.runs[sSelectedRun];
    ImGui::SetNextItemWidth(250.0f);
    const std::string label = run.scenarioId + " / seed " + std::to_string(run.seed) +
        " / repeat " + std::to_string(run.repetition);
    if (ImGui::BeginCombo("Run", label.c_str())) {
        for (std::int32_t index = 0; index < static_cast<std::int32_t>(report.runs.size()); ++index) {
            const auto& candidate = report.runs[index];
            const std::string candidateLabel = candidate.scenarioId + " / seed " +
                std::to_string(candidate.seed) + " / repeat " + std::to_string(candidate.repetition) +
                " / " + ToString(candidate.outcome);
            if (ImGui::Selectable(candidateLabel.c_str(), index == sSelectedRun)) sSelectedRun = index;
        }
        ImGui::EndCombo();
    }
    ImGui::Text("%s  frames=%u agentFrames=%u failedAgentFrames=%u runner=%.3fms",
        ToString(run.outcome), run.frames, run.agentFrames, run.failedAgentFrames, run.runnerMilliseconds);
    ImGui::Text("Nav %u/%u failed  Perception %u  Crowd %u  EQS %u  Peak source %.3fms",
        run.navigationQueries, run.navigationFailures, run.perceivedStimuli,
        run.crowdNeighborTests, run.eqsCandidateTests, run.peakSimulationMilliseconds);
    if (ImGui::TreeNodeEx("Coverage", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::Text("Behavior nodes %u", static_cast<std::uint32_t>(run.behaviorNodeHits.size()));
        for (const auto& [id, hits] : run.behaviorNodeHits) ImGui::BulletText("%s: %u", id.c_str(), hits);
        ImGui::Text("EQS tests %u", static_cast<std::uint32_t>(run.eqsTestHits.size()));
        for (const auto& [id, hits] : run.eqsTestHits) ImGui::BulletText("%s: %u", id.c_str(), hits);
        ImGui::TreePop();
    }
    for (const auto& failure : run.failures)
        ImGui::TextWrapped("[%s] frame %llu: %s", failure.code.c_str(),
            static_cast<unsigned long long>(failure.frameIndex), failure.message.c_str());
}

} // namespace editor
