#include "../tools/frontend/test_switches.h"
#include <cassert>
#include <cctype>
#include <string_view>

using namespace RetunedFrontend;

int main(int argc, char** argv) {
    assert(argc == 2);
    const std::filesystem::path directory = std::filesystem::path(argv[1]) / "cache";
    // The folder need not exist yet: an absent marker is the default.
    const TestSwitch offMarker{"Off marker", "feature.off", false};
    const TestSwitch onMarker{"On marker", "feature.on", true};
    assert(TestSwitchOn(directory, offMarker) && !TestSwitchOn(directory, onMarker));
    assert(SetTestSwitch(directory, offMarker, false) && std::filesystem::exists(directory / "feature.off"));
    assert(!TestSwitchOn(directory, offMarker));
    assert(std::filesystem::file_size(directory / "feature.off") == 0U);
    assert(SetTestSwitch(directory, offMarker, false)); // again: no error
    assert(SetTestSwitch(directory, offMarker, true) && !std::filesystem::exists(directory / "feature.off"));
    assert(SetTestSwitch(directory, offMarker, true));
    assert(SetTestSwitch(directory, onMarker, true) && std::filesystem::exists(directory / "feature.on"));
    assert(TestSwitchOn(directory, onMarker));
    assert(SetTestSwitch(directory, onMarker, false) && !TestSwitchOn(directory, onMarker));
    // Setting a switch, either way, removes the file named for it and nothing else.
    const TestSwitch counted{"Counted", "counted.off", false, "counted.attempts"};
    for (const bool on : {false, false, true, true}) {
        std::ofstream(directory / "counted.attempts") << "4 key\n";
        std::ofstream(directory / "other.attempts") << "4 key\n";
        assert(SetTestSwitch(directory, counted, on) && TestSwitchOn(directory, counted) == on);
        assert(!std::filesystem::exists(directory / "counted.attempts"));
        assert(std::filesystem::exists(directory / "other.attempts"));
    }
    // A folder that cannot be created reports the failure.
    std::ofstream(directory / "file").put('x');
    assert(!SetTestSwitch(directory / "file", onMarker, true));

    // The markers are the renderer's, and the labels are sentence case.
    bool async = false, family = false, threads = false, clear = false;
    for (const auto& option : TestSwitches) {
        const std::string_view label = option.Label, marker = option.Marker;
        async |= marker == "retuned_async_shaders.off" && !option.MarkerMeansOn;
        family |= marker == "retuned_vertex_family.off" && !option.MarkerMeansOn && option.ResetOnChange != nullptr &&
                  std::string_view(option.ResetOnChange) == "retuned_vertex_family_v2.attempts";
        threads |= marker == "retuned_threads.on" && option.MarkerMeansOn;
        clear |= marker == "retuned_clear_shader_caches.once" && option.MarkerMeansOn;
        if (marker != "retuned_vertex_family.off") assert(option.ResetOnChange == nullptr);
        assert(!label.empty() && std::isupper(static_cast<unsigned char>(label[0])));
        for (size_t i = 1; i + 1 < label.size(); ++i)
            if (label[i - 1] == ' ' && std::isupper(static_cast<unsigned char>(label[i])))
                assert(std::isupper(static_cast<unsigned char>(label[i + 1]))); // only acronyms (CPU)
    }
    assert(async && family && threads && clear);
    return 0;
}
