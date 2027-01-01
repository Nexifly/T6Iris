#pragma once
#include "D3D11.hpp"
#include "Components/CaptureManager.hpp"
#include "Nexifly/Components/CapturePreflight.hpp"
#include "Components/FrozenSpans.hpp"
#include "Nexifly/Components/ImportedPropSolo.hpp"
#include "Components/Playback.hpp"
#include "Components/Rewinding.hpp"
#include "Mod.hpp"
#include "Nexifly/UI/ShotReviewLogic.hpp"
#include "UI/Toasts.hpp"
#include <chrono>
#include <wrl/client.h>
#include <d3d11.h>

namespace IWXMVM::UI::ShotReview
{
    struct Frame { std::uint32_t tick; std::vector<std::uint32_t> pixels; };
    inline D3D11::GameViewTexture reference;
    inline D3D11::GameViewTexture pendingReference;
    inline bool discard = false, compare = false, filling = false, playing = false;
    inline std::optional<ShotReviewLogic::ReferenceFrame> pendingFrame;
    inline int lastPanelFrame = -1;
    inline ShotReviewLogic::ViewStamp gameViewSource;
    inline std::string displayedReplay;
    inline float split = .5f;
    inline std::vector<Frame> frames;
    inline Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
    inline Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> view;
    inline std::uint32_t reset = 0;
    inline int index = 0, uploaded = -1;
    inline unsigned width = 0, height = 0;
    inline double started = 0;
    inline std::string film;
    inline std::optional<ShotReviewLogic::ReferenceFrame> referenceFrame;
    inline std::uint32_t inPoint = 0, outPoint = 0, interval = 80;
    inline bool useRange = false, adaptive = true;
    inline bool previewReadback = false;
    inline std::optional<ShotReviewLogic::Size> samplingSource;
    inline std::optional<ShotReviewLogic::Range> samplingRange;
    inline ShotReviewLogic::Cadence cadence;
    inline const char* status = nullptr;

    inline void ReleasePreviewReadback()
    {
        if (!std::exchange(previewReadback, false)) return;
        // Footage takes over the single shared staging cache. Capture owns its cleanup from here.
        const auto& capture = Components::CaptureManager::Get();
        if (!capture.IsCapturing() && !capture.IsRestarting())
            D3D11::ReleaseFrameReading();
    }

    inline void ClearFrames()
    {
        ReleasePreviewReadback();
        frames.clear();
        playing = filling = false;
        index = 0;
        uploaded = -1;
        width = height = 0;
        samplingSource.reset();
        samplingRange.reset();
        cadence = {};
        interval = ShotReviewLogic::NormalInterval;
        status = nullptr;
        view.Reset();
        texture.Reset();
    }

    inline void Clear()
    {
        ClearFrames();
        D3D11::Release(reference);
        D3D11::Release(pendingReference);
        film.clear();
        referenceFrame.reset();
        pendingFrame.reset();
        lastPanelFrame = -1;
        discard = compare = false;
        inPoint = outPoint = 0;
        useRange = false;
    }

    inline void MatchReviewContext(const std::string& name, std::uint32_t generation)
    {
        if (generation != reset || (!film.empty() && film != name))
            Clear();
        reset = generation;
        film = name;
    }

    inline void MarkGameViewSource(std::string_view resolvedPath, bool ready, bool streamSelected)
    {
        displayedReplay = resolvedPath;
        gameViewSource.Observe(ImGui::GetFrameCount(), ready, streamSelected);
    }

    inline std::optional<ShotReviewLogic::ReferenceFrame> CurrentReferenceFrame(bool streamSelected)
    {
        if (Components::ImportedPropSolo::Preview.BlockOutput() != Components::ImportedPropSolo::OutputBlock::None)
            return std::nullopt;
        if (gameViewSource.Current(ImGui::GetFrameCount(), streamSelected) != ShotReviewLogic::ViewSource::FullFrame)
            return std::nullopt;
        const auto game = Mod::GetGameInterface();
        const auto& capture = Components::CaptureManager::Get();
        if (!game || game->GetGame() != Types::Game::T6 || game->GetGameState() != Types::GameState::InDemo ||
            capture.IsCapturing() || capture.IsRestarting() || game->IsDemoSeeking() ||
            Components::Rewinding::IsRewinding())
            return std::nullopt;
        const auto size = D3D11::GetBackBufferSize();
        if (!size || size->x <= 0 || size->y <= 0) return std::nullopt;
        const auto demo = game->GetDemoInfo();
        if (!ShotReviewLogic::SameResolvedReplay(displayedReplay, demo.path)) return std::nullopt;
        const auto tick = capture.GetDrawnTick();
        return ShotReviewLogic::ReferenceFrame{demo.path, ImGui::GetFrameCount(), D3D11::GetResetCount(), tick,
            Components::FrozenSpans::ToWorld(*Components::Playback::GetFrozenSpans(), tick),
            {static_cast<unsigned>(size->x), static_cast<unsigned>(size->y)}};
    }

    inline void StopSampling(const char* detail)
    {
        ReleasePreviewReadback();
        filling = false;
        status = detail;
    }

    inline void PanelClosed()
    {
        if (filling) StopSampling("Sampling stopped when Shot review closed.");
        playing = false;
    }

    inline bool NeedsGameView() { return !film.empty() || reference.view || pendingReference.view || discard; }

    inline void RetireAndPublishReference()
    {
        // Game View is drawn before Capture in the same ImGui frame. Whether the old texture
        // was cleared or replaced, only release it after that frame has been submitted.
        if (lastPanelFrame == ImGui::GetFrameCount()) return;
        if (discard)
        {
            D3D11::Release(reference);
            referenceFrame.reset();
            discard = false;
        }
        if (pendingFrame)
        {
            if (ShotReviewLogic::SameResolvedReplay(pendingFrame->film, film) && pendingFrame->reset == reset)
            {
                D3D11::Release(reference);
                reference = std::exchange(pendingReference, D3D11::GameViewTexture{});
                referenceFrame = std::move(pendingFrame);
            }
            D3D11::Release(pendingReference);
            pendingFrame.reset();
        }
    }

    inline void PinCurrentFrame(const ShotReviewLogic::ReferenceFrame& at, bool streamSelected)
    {
        // Capture exactly the frame shown when clicked. The next Game View only adopts the
        // already copied GPU texture; it never takes a new snapshot for this command.
        if (!ShotReviewLogic::MayCaptureReference(at, CurrentReferenceFrame(streamSelected)))
            return Toasts::Show("Reference canceled: the requested replay frame is no longer ready.");
        D3D11::GameViewTexture candidate;
        if (D3D11::CaptureBackBuffer(candidate) && candidate.width == at.backBuffer.cols &&
            candidate.height == at.backBuffer.rows &&
            ShotReviewLogic::MayCaptureReference(at, CurrentReferenceFrame(streamSelected)))
        {
            D3D11::Release(pendingReference);
            pendingReference = std::exchange(candidate, D3D11::GameViewTexture{});
            pendingFrame = at;
            discard = false;
        }
        else Toasts::Show("Could not capture the requested replay frame.");
        D3D11::Release(candidate);
    }

    inline bool CanGoToReference(const ShotReviewLogic::ReferenceFrame& at,
                                 const std::optional<ShotReviewLogic::ReferenceFrame>& live)
    {
        using namespace Components;
        return live && !filling && !Playback::IsGameFrozen() &&
               ShotReviewLogic::SameResolvedReplay(at.film, live->film) &&
               at.reset == live->reset && at.backBuffer == live->backBuffer &&
               at.drawnTick <= Playback::GetTimelineEnd() &&
               FrozenSpans::ToWorld(*Playback::GetFrozenSpans(), at.drawnTick) == at.sourceTick;
    }

    inline void GoToReference(const ShotReviewLogic::ReferenceFrame& at, bool streamSelected)
    {
        // Check again after drawing the panel; a file switch or a different view never receives this seek.
        if (!CanGoToReference(at, CurrentReferenceFrame(streamSelected)))
            return Toasts::Show("The pinned frame is no longer available on this timeline.");
        using namespace Components;
        if (!Playback::IsPaused()) Playback::TogglePaused();
        Playback::SeekTimeline(at.drawnTick, true);
    }

    inline void Overlay(const std::string& name, ImVec2 pos, ImVec2 size, bool ready)
    {
        MatchReviewContext(name, D3D11::GetResetCount());
        RetireAndPublishReference();
        if (lastPanelFrame < 0 || lastPanelFrame + 1 < ImGui::GetFrameCount()) PanelClosed();
        if (!ready || !compare || !reference.view ||
            !ShotReviewLogic::SameResolvedReplay(film, displayedReplay) ||
            gameViewSource.Current(ImGui::GetFrameCount(), false) != ShotReviewLogic::ViewSource::FullFrame)
            return;
        const auto target = D3D11::GetBackBufferSize();
        if (!target || target->x != static_cast<float>(reference.width) ||
            target->y != static_cast<float>(reference.height)) return;
        const auto old = ImGui::GetCursorScreenPos();
        const float x = pos.x + size.x * split;
        ImGui::SetCursorScreenPos(pos);
        ImGui::PushClipRect(pos, {x, pos.y+size.y}, true);
        D3D11::DrawOpaqueImage((ImTextureID)reference.view, size);
        ImGui::PopClipRect();
        ImGui::SetCursorScreenPos(old);
        ImGui::GetWindowDrawList()->AddLine({x,pos.y},{x,pos.y+size.y},IM_COL32(255,255,255,210),2.f);
    }

    inline void Sample(const ShotReviewLogic::ReferenceFrame& at, bool streamSelected)
    {
        using namespace ShotReviewLogic;
        const auto tick = at.drawnTick;
        const auto last = frames.empty() ? std::nullopt : std::optional(frames.back().tick);
        if (samplingSource && *samplingSource != at.backBuffer)
            return StopSampling("Stopped: the game's frame size changed.");
        const auto action = Next(tick, last, interval, samplingRange);
        if (action == Action::Rewound) return StopSampling("Stopped: demo moved backwards.");
        if (action == Action::Complete)
            return StopSampling(!last ? "The playhead skipped past the preview range." :
                                *last == samplingRange->end ? "Reached the out point." :
                                "Finished without an exact Out frame (playback skipped it).");
        if (action == Action::Wait) return;
        if (last && frames.size() >= Capacity({width, height}))
            return StopSampling("Reached the preview memory limit.");
        if (!MayCaptureReference(at, CurrentReferenceFrame(streamSelected)))
            return StopSampling("The full-frame replay view changed before sampling.");
        const bool rgba = D3D11::GetFramePixelFormat() == "rgba";
        const auto began = std::chrono::steady_clock::now();
        const char* failure = "Could not read the game frame.";
        // ReadFrame may allocate/make a staging surface even when the subsequent copy/read fails.
        previewReadback = true;
        if (!D3D11::ReadFrame([&](const std::uint8_t* pixels, std::uint32_t pitch, unsigned w, unsigned h) {
            if (!pixels || w != at.backBuffer.cols || h != at.backBuffer.rows || w > pitch / 4) return;
            const auto [cols, rows] = last ? Size{width, height} : PreviewSize(at.backBuffer, samplingRange, adaptive);
            width = cols;
            height = rows;
            if (frames.size() >= Capacity({cols, rows})) { failure = "Reached the preview memory limit."; return; }
            // Never propagate an allocation failure through the mapped staging texture.
            Frame frame{tick, {}};
            try
            {
                if (frames.empty()) frames.reserve(Capacity({cols, rows}));
                frame.pixels.resize(cols*rows);
            }
            catch (const std::bad_alloc&) { failure = "Insufficient memory for preview."; return; }
            for (unsigned y=0; y<rows; ++y)
                for (unsigned x=0; x<cols; ++x)
                {
                    const auto p = pixels + (std::size_t(y)*h/rows)*pitch + (std::size_t(x)*w/cols)*4;
                    frame.pixels[y*cols+x] = 0xff000000u | p[rgba ? 0 : 2] |
                        (unsigned(p[1])<<8) | (unsigned(p[rgba ? 2 : 0])<<16);
                }
            frames.push_back(std::move(frame));
            failure = nullptr;
        }) || failure) return StopSampling(failure ? failure : "Could not read the game frame.");
        if (!MayCaptureReference(at, CurrentReferenceFrame(streamSelected)))
        {
            frames.pop_back();
            if (frames.empty()) width = height = 0;
            return StopSampling("The full-frame replay view changed during sampling.");
        }
        samplingSource = at.backBuffer;
        if (adaptive)
        {
            const auto elapsed = std::chrono::steady_clock::now() - began;
            cadence.Observe(std::chrono::duration<double, std::milli>(elapsed).count());
        }
        interval = FitInterval(samplingRange, Capacity({width, height}), cadence.Interval());
        if (samplingRange && tick == samplingRange->end)
            StopSampling("Reached the out point.");
    }

    inline bool Upload()
    {
        auto* device = D3D11::GetDevice();
        auto* context = D3D11::GetContext();
        if (!device || !context || frames.empty()) return false;
        if (!view)
        {
            D3D11_TEXTURE2D_DESC desc{};
            desc.Width = width; desc.Height = height;
            desc.ArraySize = desc.MipLevels = desc.SampleDesc.Count = 1;
            desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            if (FAILED(device->CreateTexture2D(&desc,nullptr,texture.ReleaseAndGetAddressOf())) ||
                FAILED(device->CreateShaderResourceView(texture.Get(),nullptr,view.ReleaseAndGetAddressOf())))
                return false;
            uploaded = -1;
        }
        if (uploaded != index)
        {
            context->UpdateSubresource(texture.Get(),0,nullptr,frames[index].pixels.data(),width*4,0);
            uploaded = index;
        }
        return true;
    }

    inline void Panel(bool streamSelected)
    {
        ImGui::PushID("NativeShotReview");
        const auto current = CurrentReferenceFrame(streamSelected);
        if (current && film.empty()) MatchReviewContext(current->film, current->reset);
        RetireAndPublishReference();
        lastPanelFrame = ImGui::GetFrameCount();
        const bool ready = current && current->film == film && current->reset == reset;
        if (!ready)
        {
            if (filling) StopSampling("Sampling stopped while the replay view was unavailable.");
            playing = false;
        }
        const auto panelRight = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
        const auto inlineIfFits = [&](const char* label, float chrome = 0.0f) {
            const auto needed = ImGui::CalcTextSize(label).x + ImGui::GetStyle().ItemSpacing.x + chrome;
            if (ImGui::GetItemRectMax().x + needed <= panelRight) ImGui::SameLine();
        };
        const auto buttonChrome = 2.0f * ImGui::GetStyle().FramePadding.x;
        const auto muted = [](const std::string& text) {
            ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
            ImGui::TextWrapped("%s", text.c_str());
            ImGui::PopStyleColor();
        };
        ImGui::TextUnformatted("Comparison reference");
        ImGui::BeginDisabled(!ready);
        if (ImGui::Button("Pin current frame")) PinCurrentFrame(*current, streamSelected);
        ImGui::EndDisabled();
        if (!ready)
        {
            const auto source = gameViewSource.Current(ImGui::GetFrameCount(), streamSelected);
            const auto solo = Components::ImportedPropSolo::Preview.BlockOutput();
            if (solo == Components::ImportedPropSolo::OutputBlock::SoloActive)
                muted("Exit imported model solo in Timeline to review the full frame.");
            else if (solo == Components::ImportedPropSolo::OutputBlock::FullFramePending)
                muted("Waiting for the full scene to redraw.");
            else if (source == ShotReviewLogic::ViewSource::Stream)
                muted("Shot review is paused for stream preview. Turn off the stream eye to review the full frame.");
            else if (source == ShotReviewLogic::ViewSource::ReturningFromStream)
                muted("Waiting for a clean full-frame view after leaving stream preview.");
            else if (source == ShotReviewLogic::ViewSource::FullFrame && displayedReplay.empty())
                muted("The replay file is not yet identified. Shot review needs a resolved replay path.");
            else
                muted("Wait for a ready replay frame in Game View.");
        }
        const auto* pinned = discard ? nullptr : pendingFrame && pendingReference.view ? &*pendingFrame :
                                                 referenceFrame && reference.view ? &*referenceFrame : nullptr;
        const bool hasReference = pinned != nullptr;
        std::optional<ShotReviewLogic::ReferenceFrame> seekReference;
        if (pinned)
        {
            const auto label = Components::CapturePreflight::ReplayLabel(pinned->film);
            const auto timeline = Toasts::FormatTime(pinned->drawnTick);
            ImGui::TextWrapped("%s / %s", label.c_str(), timeline.c_str());
            if (pinned->drawnTick != pinned->sourceTick)
                ImGui::TextDisabled("Source %s", Toasts::FormatTime(pinned->sourceTick).c_str());
        }
        ImGui::BeginDisabled(!hasReference);
        ImGui::Checkbox("Compare in Game View", &compare);
        if (compare)
        {
            ImGui::SetNextItemWidth(-FLT_MIN);
            auto percent = split * 100.0f;
            if (ImGui::SliderFloat("##reviewSplit", &percent, 0.0f, 100.0f, "Reference %.0f%% of view",
                                   ImGuiSliderFlags_AlwaysClamp)) split = percent / 100.0f;
        }
        if (pinned)
        {
            ImGui::BeginDisabled(!CanGoToReference(*pinned, current));
            if (ImGui::Button("Go to reference")) seekReference = *pinned;
            ImGui::EndDisabled();
            ImGui::SetItemTooltip("Pause and return to the pinned frame on this replay's timeline.");
            inlineIfFits("Clear reference", buttonChrome);
        }
        if (ImGui::Button("Clear reference"))
        {
            D3D11::Release(pendingReference);
            pendingFrame.reset();
            compare = false;
            split = .5f;
            discard = true;
        }
        ImGui::EndDisabled();
        ImGui::Separator();
        ImGui::TextUnformatted("RAM preview");
        ImGui::BeginDisabled(filling || !ready);
        ImGui::Checkbox("Limit to a range", &useRange);
        inlineIfFits("Adaptive sampling", ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x);
        ImGui::Checkbox("Adaptive sampling", &adaptive);
        ImGui::SetItemTooltip("Fits preview detail to the marked range and slows expensive reads. Recordings stay unchanged.");
        if (useRange)
        {
            if (ImGui::Button("Set In")) inPoint = Components::Playback::GetTimelineTick();
            inlineIfFits("Set Out", buttonChrome);
            if (ImGui::Button("Set Out")) outPoint = Components::Playback::GetTimelineTick();
            inlineIfFits("Use Capture Range", buttonChrome);
            if (ImGui::Button("Use Capture Range"))
            {
                const auto& settings = Components::CaptureManager::Get().GetCaptureSettings();
                inPoint = settings.startTick;
                outPoint = settings.endTick;
            }
            ImGui::TextWrapped("In %s  /  Out %s", Toasts::FormatTime(inPoint).c_str(),
                               Toasts::FormatTime(outPoint).c_str());
            if (Components::Playback::GetTimelineTick() > inPoint)
                muted("For the whole range, move the playhead to or before In.");
        }
        ImGui::EndDisabled();
        const ShotReviewLogic::Range requested{inPoint, outPoint};
        const bool valid = !useRange || (requested.Fits(Components::Playback::GetTimelineEnd()) &&
                                        Components::Playback::GetTimelineTick() <= outPoint);
        ImGui::BeginDisabled(!ready || (!filling && !valid));
        if (ImGui::Button(filling ? "Stop sampling" : useRange ? "Start range preview" : "Sample from playhead"))
        {
            if (filling) StopSampling("Sampling stopped.");
            else
            {
                ClearFrames();
                if (useRange) samplingRange = requested;
                filling = true;
            }
        }
        ImGui::EndDisabled();
        inlineIfFits("Clear preview", buttonChrome);
        if (ImGui::Button("Clear preview")) ClearFrames();
        if (!valid) muted("Set In before Out and move the playhead to or before Out.");
        muted("Play the demo to sample displayed frames; this is not a frame-exact capture.");
        if (filling)
        {
            try { Sample(*current, streamSelected); }
            catch (const std::bad_alloc&) { StopSampling("Insufficient memory for preview."); }
        }
        if (status) muted(status);
        else if (filling)
            muted(std::format("Sampling every {} ms or slower{}", interval, cadence.slow ? " (slow readback)" : ""));
        if (ready && !frames.empty())
        {
            if (ImGui::Button(playing ? "Pause preview" : "Loop preview"))
            {
                ReleasePreviewReadback();
                filling = false;
                playing = !playing;
                started = ImGui::GetTime() - (frames[index].tick-frames.front().tick)/1000.;
            }
            if (playing)
            {
                const auto elapsed = std::fmod((ImGui::GetTime()-started)*1000.,
                    double(frames.back().tick-frames.front().tick)+interval);
                const auto tick = std::uint64_t(frames.front().tick) + static_cast<std::uint64_t>(elapsed);
                const auto after = std::upper_bound(frames.begin(),frames.end(),tick,
                    [](std::uint64_t t, const Frame& f){return t<f.tick;});
                index = std::max(0,int(after-frames.begin())-1);
            }
            ImGui::SetNextItemWidth(std::max(1.f, ImGui::GetContentRegionAvail().x -
                ImGui::CalcTextSize("Frame").x - ImGui::GetStyle().ItemInnerSpacing.x));
            if (ImGui::SliderInt("Frame", &index, 0, int(frames.size())-1, "%d", ImGuiSliderFlags_AlwaysClamp))
                playing = false;
            ImGui::TextWrapped("%.2f s  /  %zu frames  /  %u x %u  /  %.1f MiB", frames[index].tick/1000.f,
                frames.size(), width, height, frames.size()*double(width)*height*4/1048576.);
            const float w = std::max(1.f,ImGui::GetContentRegionAvail().x);
            if (Upload()) ImGui::Image((ImTextureID)view.Get(), {w,w*height/width});
        }
        ImGui::PopID();
        // A backward seek can rebuild replay state. Finish reading this panel and its transient textures first.
        if (seekReference) GoToReference(*seekReference, streamSelected);
    }
}
