// ReTuned: the start menu hides the preparation screen, so the first-launch
// work of the vertex family (retuned_vertex_family.h) is named here.
void NativePreparationScreen::DrawRetunedShaderNote(const Fast::Renderer3ds::RetunedShaderNote& note,
                                                    Clock::time_point now) {
    using State = Fast::Renderer3ds::RetunedShaderNote::State;
    constexpr double kReadySeconds = 4.0;
    char text[128];
    if (note.Phase == State::Preparing) {
        mRetunedReadySeen = false;
        std::snprintf(text, sizeof(text), "Preparing shaders: %zu / %zu (one time only, keep the app open)",
                      note.Prepared, note.Parts);
    } else if (note.Phase == State::Ready) {
        if (!mRetunedReadySeen) {
            mRetunedReadySeen = true;
            mRetunedReadySince = now;
        }
        if (Seconds(mRetunedReadySince, now) > kReadySeconds) return;
        if (note.Failed != 0U)
            std::snprintf(text, sizeof(text), "Shaders ready (%zu could not be prepared)", note.Failed);
        else
            std::snprintf(text, sizeof(text), "Shaders ready");
    } else if (note.Phase == State::Off) {
        std::snprintf(text, sizeof(text), "Shader preparation is off: %s", note.Reason);
    } else {
        return;
    }
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImDrawList* draw = ImGui::GetForegroundDrawList(const_cast<ImGuiViewport*>(viewport));
    ImFont* font = ImGui::GetFont();
    const float size = ImGui::GetFontSize() * 0.8F;
    const ImVec2 extent = font->CalcTextSizeA(size, FLT_MAX, 0.0F, text);
    const ImVec2 at(viewport->Pos.x + (viewport->Size.x - extent.x) * 0.5F,
                    viewport->Pos.y + viewport->Size.y - extent.y * 2.0F);
    draw->AddRectFilled(ImVec2(at.x - size * 0.6F, at.y - size * 0.25F),
                        ImVec2(at.x + extent.x + size * 0.6F, at.y + extent.y + size * 0.25F),
                        IM_COL32(0, 0, 0, 140), size * 0.4F);
    draw->AddText(font, size, at, IM_COL32(220, 220, 220, 255), text);
}
