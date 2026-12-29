#include "../../EngineRuntimeZeal/ZealConstants.h"
#include "EditorPanel.h"
#include "EditorPanelHelpers.h"
#include "../Editor.h"
#include "../EditorPreferences.h"

#include <GLFW/glfw3.h>
#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace {

class ProfilerPanel final : public EditorPanel {
public:
    ProfilerPanel() { open = false; }

    const char* Id() const override { return "Profiler"; }
    const char* Name() const override { return ZealUI::TR("Profiler", "Profiler (Rendimiento)"); }
    bool DisableDuringPlay() const override { return false; }

    void Draw(Editor& editor, float dt) override {
        (void)dt;
        editor.DrawProfilerPanel(&open);
    }
};

ImU32 ColorHex(int r, int g, int b, int a = 255) {
    return IM_COL32(r, g, b, a);
}

ImVec4 ColorVec4(int r, int g, int b, int a = 255) {
    return ImVec4(static_cast<float>(r) / 255.0f, static_cast<float>(g) / 255.0f,
                  static_cast<float>(b) / 255.0f, static_cast<float>(a) / 255.0f);
}

void DrawLegendSwatch(ImU32 color, const char* label) {
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(ImVec2(pos.x, pos.y + 3.0f), ImVec2(pos.x + 10.0f, pos.y + 13.0f), color, 2.0f);
    ImGui::Dummy(ImVec2(13.0f, 14.0f));
    ImGui::SameLine(0.0f, 2.0f);
    ImGui::TextUnformatted(label);
}

void DrawKpiCardFrame(const ImVec2& minPos, const ImVec2& maxPos, const ZealUI::ThemePalette& pal, ImU32 accentBar) {
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(minPos, maxPos, ImGui::GetColorU32(pal.bgCard), 6.0f);
    draw->AddRect(minPos, maxPos, ImGui::GetColorU32(pal.borderSubtle), 6.0f, 0, 1.0f);
    draw->AddRectFilled(ImVec2(minPos.x, minPos.y + 4.0f), ImVec2(minPos.x + 3.0f, maxPos.y - 4.0f), accentBar, 1.5f);
}

void DrawProgressBarMini(ImDrawList* draw, const ImVec2& minPos, float width, float height, float fraction,
                         ImU32 bgCol, ImU32 fillCol) {
    const float clamped = std::clamp(fraction, 0.0f, 1.0f);
    const ImVec2 maxPos(minPos.x + width, minPos.y + height);
    draw->AddRectFilled(minPos, maxPos, bgCol, height * 0.5f);
    if (clamped > 0.001f) {
        draw->AddRectFilled(minPos, ImVec2(minPos.x + width * clamped, maxPos.y), fillCol, height * 0.5f);
    }
}

void DrawHorizontalGuideline(ImDrawList* draw, float x0, float x1, float y, ImU32 color, const char* label) {
    const float dashLen = 5.0f;
    const float gapLen = 4.0f;
    for (float x = x0; x < x1; x += dashLen + gapLen) {
        const float xEnd = std::min(x + dashLen, x1);
        draw->AddLine(ImVec2(x, y), ImVec2(xEnd, y), color, 1.0f);
    }
    draw->AddText(ImVec2(x0 + 4.0f, y - 13.0f), color, label);
}

void FormatMemoryMb(float mb, char* buffer, std::size_t bufferSize) {
    if (mb >= 1024.0f) {
        std::snprintf(buffer, bufferSize, "%.2f GB", mb / 1024.0f);
    } else {
        std::snprintf(buffer, bufferSize, "%.0f MB", mb);
    }
}

float ValueToPlotY(float value, float maxValue, float baseY, float plotH) {
    const float norm = maxValue > 0.0f ? std::clamp(value / maxValue, 0.0f, 1.0f) : 0.0f;
    return baseY - norm * plotH;
}

} // namespace

std::unique_ptr<EditorPanel> CreateProfilerPanel() {
    return std::make_unique<ProfilerPanel>();
}

void Editor::DrawProfilerPanel(bool* pOpen) {
    using namespace ZealUI;
    const ThemePalette pal = BuildPalette();
    const std::string title = PanelTitle("Profiler", "Profiler (Rendimiento)", "Profiler");

    ImGui::SetNextWindowSize(ImVec2(820.0f, 620.0f), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin(title.c_str(), pOpen)) {
        ImGui::End();
        return;
    }

    static int scaleMode = 0; // 0 = Auto, 1 = 16.6ms, 2 = 33.3ms, 3 = 66.6ms

    const bool isPaused = profiler.IsPaused();
    const std::size_t sampleCount = profiler.SampleCount();
    const ProfilerFrameSample* inspected = profiler.InspectedSample();

    // Top control toolbar
    {
        const char* recLabel = isPaused ? TR("Resume", "Reanudar") : TR("Pause", "Pausar");
        if (RebelUI::Button(recLabel, ImVec2(0.0f, 24.0f), isPaused ? RebelUI::Kind::Primary : RebelUI::Kind::Toggle,
                            !isPaused)) {
            profiler.SetPaused(!isPaused);
        }
        ImGui::SameLine(0.0f, 6.0f);
        if (RebelUI::Button(TR("Clear", "Limpiar"), ImVec2(0.0f, 24.0f), RebelUI::Kind::Secondary)) {
            profiler.Clear();
        }
        ImGui::SameLine(0.0f, 6.0f);
        const char* vsyncLabel = editorVsync ? "VSync: ON" : "VSync: OFF";
        if (RebelUI::Button(vsyncLabel, ImVec2(0.0f, 24.0f), RebelUI::Kind::Toggle, editorVsync)) {
            editorVsync = !editorVsync;
            glfwSwapInterval(editorVsync ? 1 : 0);
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", TR("Toggle editor vertical sync (disable to measure uncapped FPS)",
                                       "Activa/desactiva VSync del editor (desactívalo para medir FPS sin tope)"));
        }
        if (profiler.SelectedIndex() >= 0) {
            ImGui::SameLine(0.0f, 6.0f);
            if (RebelUI::Button(TR("Follow Latest", "Seguir en vivo"), ImVec2(0.0f, 24.0f), RebelUI::Kind::Primary)) {
                profiler.SelectLatest();
                profiler.SetPaused(false);
            }
        }

        ImGui::SameLine(0.0f, 16.0f);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(pal.textMuted, "%s:", TR("Scale", "Escala"));
        ImGui::SameLine(0.0f, 6.0f);
        const char* scaleNames[4] = { "Auto", "16.6 ms", "33.3 ms", "66.6 ms" };
        for (int s = 0; s < 4; ++s) {
            if (s > 0) {
                ImGui::SameLine(0.0f, 3.0f);
            }
            if (RebelUI::Button(scaleNames[s], ImVec2(0.0f, 22.0f), RebelUI::Kind::Toggle, scaleMode == s)) {
                scaleMode = s;
            }
        }

        const std::string gpuBadge = profiler.GpuName().empty() ? std::string("OpenGL 4.6") : profiler.GpuName();
        const float badgeW = ImGui::CalcTextSize(gpuBadge.c_str()).x + 12.0f;
        const float rightX = ImGui::GetContentRegionAvail().x + ImGui::GetCursorPosX() - badgeW;
        if (rightX > ImGui::GetCursorPosX() + 16.0f) {
            ImGui::SameLine();
            ImGui::SetCursorPosX(rightX);
            ImGui::TextColored(pal.textMuted, "%s", gpuBadge.c_str());
        }
    }

    ImGui::Separator();

    if (inspected == nullptr) {
        ImGui::Spacing();
        ImGui::TextColored(pal.textMuted, "%s", TR("Collecting frame telemetry...", "Recopilando telemetría de frames..."));
        ImGui::End();
        return;
    }

    // Compute window averages for smoother secondary readouts
    float avgFps = 0.0f;
    float avgFrameMs = 0.0f;
    float maxFrameMs = 0.0f;
    float peakRamMb = 0.0f;
    float peakVramMb = 0.0f;
    for (std::size_t i = 0; i < sampleCount; ++i) {
        const ProfilerFrameSample& s = profiler.SampleAtChronological(i);
        avgFps += s.fps;
        avgFrameMs += s.frameTotalMs;
        maxFrameMs = std::max(maxFrameMs, s.frameTotalMs);
        peakRamMb = std::max(peakRamMb, s.ramProcessMb);
        peakVramMb = std::max(peakVramMb, s.vramProcessMb > 0.0f ? s.vramProcessMb : s.vramUsedMb);
    }
    if (sampleCount > 0) {
        const float inv = 1.0f / static_cast<float>(sampleCount);
        avgFps *= inv;
        avgFrameMs *= inv;
    }

    // Top 4 KPI summary cards (FPS, CPU/GPU Bound, RAM, VRAM)
    const float cardH = 74.0f;
    if (ImGui::BeginTable("##ProfilerKpiCards", 4, ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_PadOuterX)) {
        // Card 1: FPS & Frame Time
        ImGui::TableNextColumn();
        {
            const ImVec2 p0 = ImGui::GetCursorScreenPos();
            const float w = ImGui::GetContentRegionAvail().x;
            const ImU32 fpsColor = inspected->fps >= 58.0f ? ColorHex(52, 211, 153)
                                 : (inspected->fps >= 30.0f ? ColorHex(251, 191, 36) : ColorHex(248, 113, 113));
            DrawKpiCardFrame(p0, ImVec2(p0.x + w, p0.y + cardH), pal, fpsColor);
            ImGui::BeginGroup();
            ImGui::SetCursorScreenPos(ImVec2(p0.x + 11.0f, p0.y + 6.0f));
            ImGui::TextColored(pal.textMuted, "%s", TR("FRAME RATE", "FPS / FRAME"));
            ImGui::SetCursorScreenPos(ImVec2(p0.x + 11.0f, p0.y + 23.0f));
            ImGui::PushFont(ZealEditorUtil::BoldFont());
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(fpsColor), "%.1f FPS", inspected->fps);
            ImGui::PopFont();
            ImGui::SameLine(0.0f, 6.0f);
            ImGui::TextColored(pal.textPrimary, "%.2f ms", inspected->frameTotalMs);
            ImGui::SetCursorScreenPos(ImVec2(p0.x + 11.0f, p0.y + 47.0f));
            ImGui::TextColored(pal.textMuted, "Avg %.1f | Max %.1f ms", avgFps, maxFrameMs);
            ImGui::EndGroup();
            ImGui::Dummy(ImVec2(w, cardH));
        }

        // Card 2: CPU vs GPU Bottleneck
        ImGui::TableNextColumn();
        {
            const ImVec2 p0 = ImGui::GetCursorScreenPos();
            const float w = ImGui::GetContentRegionAvail().x;
            const bool gpuBound = inspected->gpuTotalMs > inspected->cpuActiveMs * 1.15f && inspected->gpuTotalMs > 2.0f;
            const bool cpuBound = inspected->cpuActiveMs > inspected->gpuTotalMs * 1.15f && inspected->cpuActiveMs > 2.0f;
            const ImU32 boundCol = gpuBound ? ColorHex(245, 158, 11)
                                 : (cpuBound ? ColorHex(56, 189, 248) : ColorHex(52, 211, 153));
            const char* boundTag = gpuBound ? "GPU-BOUND" : (cpuBound ? "CPU-BOUND" : "BALANCED");
            DrawKpiCardFrame(p0, ImVec2(p0.x + w, p0.y + cardH), pal, boundCol);
            ImGui::BeginGroup();
            ImGui::SetCursorScreenPos(ImVec2(p0.x + 11.0f, p0.y + 6.0f));
            ImGui::TextColored(pal.textMuted, "CPU / GPU");
            ImGui::SameLine(0.0f, 6.0f);
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(boundCol), "[%s]", boundTag);
            ImGui::SetCursorScreenPos(ImVec2(p0.x + 11.0f, p0.y + 24.0f));
            ImGui::TextColored(ColorVec4(56, 189, 248), "CPU %.2f ms", inspected->cpuActiveMs);
            ImGui::SameLine(0.0f, 8.0f);
            ImGui::TextColored(ColorVec4(245, 158, 11), "GPU %.2f ms", inspected->gpuTotalMs);
            ImGui::SetCursorScreenPos(ImVec2(p0.x + 11.0f, p0.y + 47.0f));
            ImGui::TextColored(pal.textMuted, "Draws: %u | Obj: %u", inspected->drawCalls, inspected->sceneObjects);
            ImGui::EndGroup();
            ImGui::Dummy(ImVec2(w, cardH));
        }

        // Card 3: System & Process RAM
        ImGui::TableNextColumn();
        {
            const ImVec2 p0 = ImGui::GetCursorScreenPos();
            const float w = ImGui::GetContentRegionAvail().x;
            const ImU32 ramCol = ColorHex(16, 185, 129);
            DrawKpiCardFrame(p0, ImVec2(p0.x + w, p0.y + cardH), pal, ramCol);
            char procBuf[ZealConstants::Buffers::ProfilerPanel::ProcBufCapacity]{};
            char sysUsedBuf[ZealConstants::Buffers::ProfilerPanel::SysUsedBufCapacity]{};
            char sysTotBuf[ZealConstants::Buffers::ProfilerPanel::SysTotBufCapacity]{};
            FormatMemoryMb(inspected->ramProcessMb, procBuf, sizeof(procBuf));
            FormatMemoryMb(inspected->ramSystemUsedMb, sysUsedBuf, sizeof(sysUsedBuf));
            FormatMemoryMb(inspected->ramSystemTotalMb, sysTotBuf, sizeof(sysTotBuf));
            const float sysFrac = inspected->ramSystemTotalMb > 0.0f
                ? (inspected->ramSystemUsedMb / inspected->ramSystemTotalMb) : 0.0f;

            ImGui::BeginGroup();
            ImGui::SetCursorScreenPos(ImVec2(p0.x + 11.0f, p0.y + 6.0f));
            ImGui::TextColored(pal.textMuted, "%s", TR("RAM (PROCESS)", "RAM (PROCESO)"));
            ImGui::SetCursorScreenPos(ImVec2(p0.x + 11.0f, p0.y + 23.0f));
            ImGui::PushFont(ZealEditorUtil::BoldFont());
            ImGui::TextColored(ColorVec4(52, 211, 153), "%s", procBuf);
            ImGui::PopFont();
            ImGui::SameLine(0.0f, 6.0f);
            ImGui::TextColored(pal.textMuted, "Sys %s/%s", sysUsedBuf, sysTotBuf);
            DrawProgressBarMini(ImGui::GetWindowDrawList(), ImVec2(p0.x + 11.0f, p0.y + 52.0f),
                                std::max(20.0f, w - 22.0f), 7.0f, sysFrac, ColorHex(30, 41, 59), ramCol);
            ImGui::EndGroup();
            ImGui::Dummy(ImVec2(w, cardH));
        }

        // Card 4: GPU VRAM
        ImGui::TableNextColumn();
        {
            const ImVec2 p0 = ImGui::GetCursorScreenPos();
            const float w = ImGui::GetContentRegionAvail().x;
            const ImU32 vramCol = ColorHex(14, 165, 233);
            DrawKpiCardFrame(p0, ImVec2(p0.x + w, p0.y + cardH), pal, vramCol);
            ImGui::BeginGroup();
            ImGui::SetCursorScreenPos(ImVec2(p0.x + 11.0f, p0.y + 6.0f));
            ImGui::TextColored(pal.textMuted, "GPU VRAM");
            if (inspected->vramSupported && inspected->vramTotalMb > 0.0f) {
                char appBuf[ZealConstants::Buffers::ProfilerPanel::AppBufCapacity]{};
                char usedBuf[ZealConstants::Buffers::ProfilerPanel::UsedBufCapacity]{};
                char totBuf[ZealConstants::Buffers::ProfilerPanel::TotBufCapacity]{};
                const float displayApp = inspected->vramProcessMb > 0.0f ? inspected->vramProcessMb : inspected->vramUsedMb;
                FormatMemoryMb(displayApp, appBuf, sizeof(appBuf));
                FormatMemoryMb(inspected->vramUsedMb, usedBuf, sizeof(usedBuf));
                FormatMemoryMb(inspected->vramTotalMb, totBuf, sizeof(totBuf));
                const float frac = inspected->vramUsedMb / inspected->vramTotalMb;

                ImGui::SetCursorScreenPos(ImVec2(p0.x + 11.0f, p0.y + 23.0f));
                ImGui::PushFont(ZealEditorUtil::BoldFont());
                ImGui::TextColored(ColorVec4(56, 189, 248), "%s", appBuf);
                ImGui::PopFont();
                ImGui::SameLine(0.0f, 6.0f);
                ImGui::TextColored(pal.textMuted, "GPU %s/%s", usedBuf, totBuf);
                const ImU32 barCol = frac > 0.88f ? ColorHex(248, 113, 113) : vramCol;
                DrawProgressBarMini(ImGui::GetWindowDrawList(), ImVec2(p0.x + 11.0f, p0.y + 52.0f),
                                    std::max(20.0f, w - 22.0f), 7.0f, frac, ColorHex(30, 41, 59), barCol);
            } else {
                ImGui::SetCursorScreenPos(ImVec2(p0.x + 11.0f, p0.y + 26.0f));
                ImGui::TextColored(pal.textMuted, "%s", TR("Driver telemetry N/A", "Driver sin telemetría"));
            }
            ImGui::EndGroup();
            ImGui::Dummy(ImVec2(w, cardH));
        }
        ImGui::EndTable();
    }

    ImGui::Spacing();

    // Compute Y-axis max ms for the CPU/GPU timeline charts
    float timelineMaxMs = 33.33f;
    if (scaleMode == 1) {
        timelineMaxMs = 16.67f;
    } else if (scaleMode == 2) {
        timelineMaxMs = 33.33f;
    } else if (scaleMode == 3) {
        timelineMaxMs = 66.67f;
    } else {
        float peakMs = 16.67f;
        for (std::size_t i = 0; i < sampleCount; ++i) {
            const ProfilerFrameSample& s = profiler.SampleAtChronological(i);
            peakMs = std::max(peakMs, std::max(s.cpuActiveMs, s.gpuTotalMs));
        }
        timelineMaxMs = std::max(18.0f, peakMs * 1.18f);
    }

    // Main scrollable body containing the 3 live visual graphs + inspected frame breakdown
    if (ImGui::BeginChild("##ProfilerBody", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None)) {
        const ImU32 colSim = ColorHex(56, 189, 248);
        const ImU32 colRender = ColorHex(99, 102, 241);
        const ImU32 colUi = ColorHex(168, 85, 247);
        const ImU32 colGpuLine = ColorHex(245, 158, 11);

        // Graph 1: CPU Stacked Bars + GPU Overlay Line
        {
            ImGui::PushFont(ZealEditorUtil::BoldFont());
            ImGui::TextUnformatted(TR("CPU & GPU Frame Timeline (click any bar to inspect)",
                                      "Línea de tiempo CPU y GPU (clic en una barra para inspeccionar)"));
            ImGui::PopFont();
            ImGui::SameLine(0.0f, 14.0f);
            DrawLegendSwatch(colSim, "Sim");
            ImGui::SameLine(0.0f, 8.0f);
            DrawLegendSwatch(colRender, "Render CPU");
            ImGui::SameLine(0.0f, 8.0f);
            DrawLegendSwatch(colUi, "Editor/UI");
            ImGui::SameLine(0.0f, 8.0f);
            DrawLegendSwatch(colGpuLine, "GPU Total");

            const ImVec2 canvasPos = ImGui::GetCursorScreenPos();
            const float canvasW = std::max(120.0f, ImGui::GetContentRegionAvail().x);
            const float canvasH = 148.0f;
            const ImVec2 canvasMax(canvasPos.x + canvasW, canvasPos.y + canvasH);
            ImGui::InvisibleButton("##CpuGpuTimeline", ImVec2(canvasW, canvasH));
            const bool hovered = ImGui::IsItemHovered();

            ImDrawList* draw = ImGui::GetWindowDrawList();
            draw->AddRectFilled(canvasPos, canvasMax, ColorHex(15, 20, 30), 6.0f);
            draw->AddRect(canvasPos, canvasMax, ImGui::GetColorU32(pal.borderSubtle), 6.0f);

            const float padL = 4.0f;
            const float padR = 4.0f;
            const float padT = 8.0f;
            const float padB = 4.0f;
            const float plotW = std::max(1.0f, canvasW - padL - padR);
            const float plotH = std::max(1.0f, canvasH - padT - padB);
            const float baseY = canvasMax.y - padB;
            const float barW = plotW / static_cast<float>(kProfilerHistoryCapacity);
            const std::size_t startOffset = kProfilerHistoryCapacity - sampleCount;

            if (16.67f <= timelineMaxMs) {
                DrawHorizontalGuideline(draw, canvasPos.x + padL, canvasMax.x - padR,
                                        ValueToPlotY(16.67f, timelineMaxMs, baseY, plotH),
                                        ColorHex(52, 211, 153, 140), "60 FPS (16.7 ms)");
            }
            if (33.33f <= timelineMaxMs) {
                DrawHorizontalGuideline(draw, canvasPos.x + padL, canvasMax.x - padR,
                                        ValueToPlotY(33.33f, timelineMaxMs, baseY, plotH),
                                        ColorHex(251, 191, 36, 140), "30 FPS (33.3 ms)");
            }

            // Stacked CPU bars
            for (std::size_t i = 0; i < sampleCount; ++i) {
                const ProfilerFrameSample& s = profiler.SampleAtChronological(i);
                const float x0 = canvasPos.x + padL + static_cast<float>(startOffset + i) * barW;
                const float x1 = std::max(x0 + 1.0f, x0 + barW - 1.0f);

                float accMs = 0.0f;
                const float ySimTop = ValueToPlotY(accMs + s.simCpuMs, timelineMaxMs, baseY, plotH);
                if (s.simCpuMs > 0.001f) {
                    draw->AddRectFilled(ImVec2(x0, ySimTop),
                                        ImVec2(x1, ValueToPlotY(accMs, timelineMaxMs, baseY, plotH)), colSim);
                }
                accMs += s.simCpuMs;

                const float yRenTop = ValueToPlotY(accMs + s.renderCpuMs, timelineMaxMs, baseY, plotH);
                if (s.renderCpuMs > 0.001f) {
                    draw->AddRectFilled(ImVec2(x0, yRenTop),
                                        ImVec2(x1, ValueToPlotY(accMs, timelineMaxMs, baseY, plotH)), colRender);
                }
                accMs += s.renderCpuMs;

                const float yUiTop = ValueToPlotY(accMs + s.uiCpuMs, timelineMaxMs, baseY, plotH);
                if (s.uiCpuMs > 0.001f) {
                    draw->AddRectFilled(ImVec2(x0, yUiTop),
                                        ImVec2(x1, ValueToPlotY(accMs, timelineMaxMs, baseY, plotH)), colUi);
                }
            }

            // GPU Total polyline overlay
            if (sampleCount >= 2) {
                for (std::size_t i = 1; i < sampleCount; ++i) {
                    const ProfilerFrameSample& prev = profiler.SampleAtChronological(i - 1);
                    const ProfilerFrameSample& curr = profiler.SampleAtChronological(i);
                    const float xPrev = canvasPos.x + padL + (static_cast<float>(startOffset + i - 1) + 0.5f) * barW;
                    const float xCurr = canvasPos.x + padL + (static_cast<float>(startOffset + i) + 0.5f) * barW;
                    draw->AddLine(ImVec2(xPrev, ValueToPlotY(prev.gpuTotalMs, timelineMaxMs, baseY, plotH)),
                                  ImVec2(xCurr, ValueToPlotY(curr.gpuTotalMs, timelineMaxMs, baseY, plotH)),
                                  colGpuLine, 2.0f);
                }
            }

            // Selected frame highlight marker
            if (profiler.SelectedIndex() >= 0 && static_cast<std::size_t>(profiler.SelectedIndex()) < sampleCount) {
                const float selX = canvasPos.x + padL +
                    (static_cast<float>(startOffset + static_cast<std::size_t>(profiler.SelectedIndex())) + 0.5f) * barW;
                draw->AddLine(ImVec2(selX, canvasPos.y + padT), ImVec2(selX, baseY), ColorHex(255, 255, 255, 220), 1.5f);
            }

            // Interactive hover tooltip and click-to-inspect
            if (hovered && sampleCount > 0) {
                const float mouseX = ImGui::GetIO().MousePos.x;
                const int rawSlot = static_cast<int>((mouseX - (canvasPos.x + padL)) / barW);
                const int sampleIdx = rawSlot - static_cast<int>(startOffset);
                if (sampleIdx >= 0 && static_cast<std::size_t>(sampleIdx) < sampleCount) {
                    const float hx = canvasPos.x + padL + (static_cast<float>(rawSlot) + 0.5f) * barW;
                    draw->AddLine(ImVec2(hx, canvasPos.y + padT), ImVec2(hx, baseY), ColorHex(255, 255, 255, 110), 1.0f);
                    if (ImGui::IsMouseClicked(0)) {
                        profiler.SetSelectedIndex(sampleIdx);
                        profiler.SetPaused(true);
                    }
                    const ProfilerFrameSample& hs = profiler.SampleAtChronological(static_cast<std::size_t>(sampleIdx));
                    ImGui::BeginTooltip();
                    ImGui::Text("Frame #%llu (%s)", static_cast<unsigned long long>(hs.frameIndex),
                                hs.playMode ? "PLAY" : "EDIT");
                    ImGui::Separator();
                    ImGui::Text("FPS: %.1f (%.2f ms wall)", hs.fps, hs.frameTotalMs);
                    ImGui::TextColored(ColorVec4(56, 189, 248), "CPU Total: %.2f ms (Sim %.2f | Render %.2f | UI %.2f)",
                                       hs.cpuActiveMs, hs.simCpuMs, hs.renderCpuMs, hs.uiCpuMs);
                    ImGui::TextColored(ColorVec4(245, 158, 11), "GPU Total: %.2f ms", hs.gpuTotalMs);
                    ImGui::Text("Animation CPU %.3f ms | Studio GPU %.3f ms", hs.animationCpuMs, hs.studioGpuMs);
                    ImGui::TextDisabled("Skin matrices %u | Morph weights %u", hs.skinMatrices, hs.activeMorphs);
                    ImGui::TextDisabled("Draws: %u | RAM: %.0f MB | VRAM: %.0f MB",
                                        hs.drawCalls, hs.ramProcessMb,
                                        hs.vramProcessMb > 0.0f ? hs.vramProcessMb : hs.vramUsedMb);
                    ImGui::EndTooltip();
                }
            }
        }

        ImGui::Spacing();

        // Graph 2: GPU Passes Breakdown Stacked Chart + Culling / LOD Telemetry
        {
            const ImU32 colShadows = ColorHex(251, 146, 60);
            const ImU32 colPrepass = ColorHex(45, 212, 191);
            const ImU32 colSsao = ColorHex(192, 132, 252);
            const ImU32 colScene = ColorHex(52, 211, 153);
            const ImU32 colPostFx = ColorHex(244, 114, 182);

            ImGui::PushFont(ZealEditorUtil::BoldFont());
            ImGui::TextUnformatted(TR("GPU Passes Breakdown", "Desglose de Pases GPU"));
            ImGui::PopFont();
            ImGui::SameLine(0.0f, 14.0f);
            DrawLegendSwatch(colShadows, "Shadows");
            ImGui::SameLine(0.0f, 6.0f);
            DrawLegendSwatch(colPrepass, "PrePass");
            ImGui::SameLine(0.0f, 6.0f);
            DrawLegendSwatch(colSsao, "SSAO");
            ImGui::SameLine(0.0f, 6.0f);
            DrawLegendSwatch(colScene, "Scene");
            ImGui::SameLine(0.0f, 6.0f);
            DrawLegendSwatch(colPostFx, "PostFX");

            float gpuMaxMs = 16.67f;
            if (scaleMode == 1) {
                gpuMaxMs = 16.67f;
            } else if (scaleMode == 2) {
                gpuMaxMs = 33.33f;
            } else if (scaleMode == 3) {
                gpuMaxMs = 66.67f;
            } else {
                float peakGpu = 8.0f;
                for (std::size_t i = 0; i < sampleCount; ++i) {
                    peakGpu = std::max(peakGpu, profiler.SampleAtChronological(i).gpuTotalMs);
                }
                gpuMaxMs = std::max(8.0f, peakGpu * 1.2f);
            }

            const ImVec2 canvasPos = ImGui::GetCursorScreenPos();
            const float canvasW = std::max(120.0f, ImGui::GetContentRegionAvail().x);
            const float canvasH = 112.0f;
            const ImVec2 canvasMax(canvasPos.x + canvasW, canvasPos.y + canvasH);
            ImGui::InvisibleButton("##GpuPassTimeline", ImVec2(canvasW, canvasH));
            const bool hovered = ImGui::IsItemHovered();

            ImDrawList* draw = ImGui::GetWindowDrawList();
            draw->AddRectFilled(canvasPos, canvasMax, ColorHex(15, 20, 30), 6.0f);
            draw->AddRect(canvasPos, canvasMax, ImGui::GetColorU32(pal.borderSubtle), 6.0f);

            const float padL = 4.0f;
            const float padR = 4.0f;
            const float padT = 8.0f;
            const float padB = 4.0f;
            const float plotW = std::max(1.0f, canvasW - padL - padR);
            const float plotH = std::max(1.0f, canvasH - padT - padB);
            const float baseY = canvasMax.y - padB;
            const float barW = plotW / static_cast<float>(kProfilerHistoryCapacity);
            const std::size_t startOffset = kProfilerHistoryCapacity - sampleCount;

            if (16.67f <= gpuMaxMs) {
                DrawHorizontalGuideline(draw, canvasPos.x + padL, canvasMax.x - padR,
                                        ValueToPlotY(16.67f, gpuMaxMs, baseY, plotH),
                                        ColorHex(52, 211, 153, 120), "16.7 ms");
            }

            for (std::size_t i = 0; i < sampleCount; ++i) {
                const ProfilerFrameSample& s = profiler.SampleAtChronological(i);
                const float x0 = canvasPos.x + padL + static_cast<float>(startOffset + i) * barW;
                const float x1 = std::max(x0 + 1.0f, x0 + barW - 1.0f);

                const float parts[5] = { s.gpuShadowsMs, s.gpuPrepassMs, s.gpuSsaoMs, s.gpuSceneMs, s.gpuPostFxMs };
                const ImU32 cols[5] = { colShadows, colPrepass, colSsao, colScene, colPostFx };
                float acc = 0.0f;
                for (int p = 0; p < 5; ++p) {
                    if (parts[p] > 0.0005f) {
                        draw->AddRectFilled(ImVec2(x0, ValueToPlotY(acc + parts[p], gpuMaxMs, baseY, plotH)),
                                            ImVec2(x1, ValueToPlotY(acc, gpuMaxMs, baseY, plotH)), cols[p]);
                    }
                    acc += parts[p];
                }
            }

            if (profiler.SelectedIndex() >= 0 && static_cast<std::size_t>(profiler.SelectedIndex()) < sampleCount) {
                const float selX = canvasPos.x + padL +
                    (static_cast<float>(startOffset + static_cast<std::size_t>(profiler.SelectedIndex())) + 0.5f) * barW;
                draw->AddLine(ImVec2(selX, canvasPos.y + padT), ImVec2(selX, baseY), ColorHex(255, 255, 255, 220), 1.5f);
            }

            if (hovered && sampleCount > 0) {
                const float mouseX = ImGui::GetIO().MousePos.x;
                const int rawSlot = static_cast<int>((mouseX - (canvasPos.x + padL)) / barW);
                const int sampleIdx = rawSlot - static_cast<int>(startOffset);
                if (sampleIdx >= 0 && static_cast<std::size_t>(sampleIdx) < sampleCount) {
                    if (ImGui::IsMouseClicked(0)) {
                        profiler.SetSelectedIndex(sampleIdx);
                        profiler.SetPaused(true);
                    }
                    const ProfilerFrameSample& hs = profiler.SampleAtChronological(static_cast<std::size_t>(sampleIdx));
                    ImGui::BeginTooltip();
                    ImGui::Text("GPU Frame #%llu — Total: %.2f ms", static_cast<unsigned long long>(hs.frameIndex), hs.gpuTotalMs);
                    ImGui::Separator();
                    ImGui::Text("Shadows: %.2f ms | PrePass: %.2f ms | SSAO: %.2f ms", hs.gpuShadowsMs, hs.gpuPrepassMs, hs.gpuSsaoMs);
                    ImGui::Text("Scene:   %.2f ms | PostFX:  %.2f ms", hs.gpuSceneMs, hs.gpuPostFxMs);
                    ImGui::EndTooltip();
                }
            }

            // Compact inspected GPU pass + culling breakdown table
            ImGui::Spacing();
            if (ImGui::BeginTable("##GpuBreakdownTable", 2, ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchSame)) {
                ImGui::TableNextColumn();
                const float safeGpu = std::max(0.001f, inspected->gpuTotalMs);
                ImGui::Text("Shadows: %.2f ms (%.0f%%)  |  PrePass: %.2f ms (%.0f%%)",
                            inspected->gpuShadowsMs, inspected->gpuShadowsMs / safeGpu * 100.0f,
                            inspected->gpuPrepassMs, inspected->gpuPrepassMs / safeGpu * 100.0f);
                ImGui::Text("SSAO:    %.2f ms (%.0f%%)  |  Scene:   %.2f ms (%.0f%%)  |  PostFX: %.2f ms (%.0f%%)",
                            inspected->gpuSsaoMs, inspected->gpuSsaoMs / safeGpu * 100.0f,
                            inspected->gpuSceneMs, inspected->gpuSceneMs / safeGpu * 100.0f,
                            inspected->gpuPostFxMs, inspected->gpuPostFxMs / safeGpu * 100.0f);

                ImGui::TableNextColumn();
                const GpuCullStats& cs = inspected->cullStats;
                ImGui::Text("Draws: %u (Impostors: %u)  |  GPU Cull: %u sub / %u vis",
                            inspected->drawCalls, inspected->impostorDraws,
                            cs.submitted, cs.visibleGeometry + cs.visibleImpostors);
                ImGui::TextColored(pal.textMuted, "Frustum: %u | Hi-Z: %u | LOD0: %u | LOD1: %u | LOD2: %u",
                                   cs.frustumCulled, cs.hiZCulled, cs.lod0Count, cs.lod1Count, cs.lod2Count);
                ImGui::EndTable();
            }
        }

        ImGui::Spacing();

        // Graph 3: Live Memory Telemetry (Process RAM & GPU VRAM Curves)
        {
            const ImU32 colRam = ColorHex(16, 185, 129);
            const ImU32 colVramProc = ColorHex(245, 158, 11);
            const ImU32 colVramGpu = ColorHex(14, 165, 233);

            ImGui::PushFont(ZealEditorUtil::BoldFont());
            ImGui::TextUnformatted(TR("Memory Timeline (RAM & VRAM)", "Memoria en vivo (RAM y VRAM)"));
            ImGui::PopFont();
            ImGui::SameLine(0.0f, 14.0f);
            DrawLegendSwatch(colRam, "Process RAM");
            ImGui::SameLine(0.0f, 8.0f);
            DrawLegendSwatch(colVramProc, "Process VRAM");
            ImGui::SameLine(0.0f, 8.0f);
            DrawLegendSwatch(colVramGpu, "GPU VRAM Used");

            float memMaxMb = 512.0f;
            for (std::size_t i = 0; i < sampleCount; ++i) {
                const ProfilerFrameSample& s = profiler.SampleAtChronological(i);
                memMaxMb = std::max(memMaxMb, s.ramProcessMb);
                memMaxMb = std::max(memMaxMb, s.vramProcessMb);
                memMaxMb = std::max(memMaxMb, s.vramUsedMb);
            }
            memMaxMb *= 1.18f;

            const ImVec2 canvasPos = ImGui::GetCursorScreenPos();
            const float canvasW = std::max(120.0f, ImGui::GetContentRegionAvail().x);
            const float canvasH = 104.0f;
            const ImVec2 canvasMax(canvasPos.x + canvasW, canvasPos.y + canvasH);
            ImGui::InvisibleButton("##MemoryTimeline", ImVec2(canvasW, canvasH));
            const bool hovered = ImGui::IsItemHovered();

            ImDrawList* draw = ImGui::GetWindowDrawList();
            draw->AddRectFilled(canvasPos, canvasMax, ColorHex(15, 20, 30), 6.0f);
            draw->AddRect(canvasPos, canvasMax, ImGui::GetColorU32(pal.borderSubtle), 6.0f);

            const float padL = 4.0f;
            const float padR = 4.0f;
            const float padT = 8.0f;
            const float padB = 4.0f;
            const float plotW = std::max(1.0f, canvasW - padL - padR);
            const float plotH = std::max(1.0f, canvasH - padT - padB);
            const float baseY = canvasMax.y - padB;
            const float stepX = plotW / static_cast<float>(kProfilerHistoryCapacity);
            const std::size_t startOffset = kProfilerHistoryCapacity - sampleCount;

            char midLabel[ZealConstants::Buffers::ProfilerPanel::MidLabelCapacity]{};
            FormatMemoryMb(memMaxMb * 0.5f, midLabel, sizeof(midLabel));
            DrawHorizontalGuideline(draw, canvasPos.x + padL, canvasMax.x - padR,
                                    ValueToPlotY(memMaxMb * 0.5f, memMaxMb, baseY, plotH),
                                    ColorHex(148, 163, 184, 90), midLabel);

            if (sampleCount >= 2) {
                for (std::size_t i = 1; i < sampleCount; ++i) {
                    const ProfilerFrameSample& prev = profiler.SampleAtChronological(i - 1);
                    const ProfilerFrameSample& curr = profiler.SampleAtChronological(i);
                    const float x0 = canvasPos.x + padL + (static_cast<float>(startOffset + i - 1) + 0.5f) * stepX;
                    const float x1 = canvasPos.x + padL + (static_cast<float>(startOffset + i) + 0.5f) * stepX;

                    if (curr.vramSupported && curr.vramUsedMb > 0.0f) {
                        draw->AddLine(ImVec2(x0, ValueToPlotY(prev.vramUsedMb, memMaxMb, baseY, plotH)),
                                      ImVec2(x1, ValueToPlotY(curr.vramUsedMb, memMaxMb, baseY, plotH)),
                                      colVramGpu, 1.8f);
                    }
                    if (curr.vramSupported && curr.vramProcessMb > 0.0f) {
                        draw->AddLine(ImVec2(x0, ValueToPlotY(prev.vramProcessMb, memMaxMb, baseY, plotH)),
                                      ImVec2(x1, ValueToPlotY(curr.vramProcessMb, memMaxMb, baseY, plotH)),
                                      colVramProc, 2.0f);
                    }
                    draw->AddLine(ImVec2(x0, ValueToPlotY(prev.ramProcessMb, memMaxMb, baseY, plotH)),
                                  ImVec2(x1, ValueToPlotY(curr.ramProcessMb, memMaxMb, baseY, plotH)),
                                  colRam, 2.0f);
                }
            }

            if (hovered && sampleCount > 0) {
                const float mouseX = ImGui::GetIO().MousePos.x;
                const int rawSlot = static_cast<int>((mouseX - (canvasPos.x + padL)) / stepX);
                const int sampleIdx = rawSlot - static_cast<int>(startOffset);
                if (sampleIdx >= 0 && static_cast<std::size_t>(sampleIdx) < sampleCount) {
                    const ProfilerFrameSample& hs = profiler.SampleAtChronological(static_cast<std::size_t>(sampleIdx));
                    ImGui::BeginTooltip();
                    ImGui::Text("Memory Frame #%llu", static_cast<unsigned long long>(hs.frameIndex));
                    ImGui::Separator();
                    ImGui::TextColored(ColorVec4(52, 211, 153), "Process RAM: %.0f MB (Private: %.0f MB)",
                                       hs.ramProcessMb, hs.ramPrivateMb);
                    ImGui::Text("System RAM:  %.2f / %.2f GB", hs.ramSystemUsedMb / 1024.0f, hs.ramSystemTotalMb / 1024.0f);
                    if (hs.vramSupported) {
                        ImGui::TextColored(ColorVec4(245, 158, 11), "Process VRAM: %.0f MB", hs.vramProcessMb);
                        ImGui::TextColored(ColorVec4(56, 189, 248), "GPU VRAM:     %.0f / %.0f MB (Free: %.0f MB)",
                                           hs.vramUsedMb, hs.vramTotalMb, hs.vramAvailableMb);
                    }
                    ImGui::EndTooltip();
                }
            }

            // Compact peak summary footer
            ImGui::TextColored(pal.textMuted, "Peak Process RAM: %.0f MB (Private: %.0f MB)  |  Peak VRAM: %.0f MB",
                               peakRamMb, inspected->ramPrivateMb, peakVramMb);
        }
    }
    ImGui::EndChild();

    ImGui::End();
}
