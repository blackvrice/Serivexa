// Serivexa::Json 만 링크한 소비자 (공개 헤더 · 설치된 라이브러리만 사용)
#include <serivexa/json/Json.hpp>

#include <cstdio>
#include <string>
#include <vector>

struct Settings {
    std::string name;
    int volume = 0;
    std::vector<double> curve;

    template <class Archive>
    void serialize(Archive& ar) {
        ar.field("name", name);
        ar.field("volume", volume);
        ar.field("curve", curve);
    }
};

int main() {
    const Settings in{"main", 7, {0.0, 0.5, 1.0}};
    auto text = serivexa::json::serialize(in);
    if (!text || *text != R"({"name":"main","volume":7,"curve":[0.0,0.5,1.0]})") {
        std::puts("serialize failed");
        return 1;
    }
    auto out = serivexa::json::deserialize<Settings>(*text);
    if (!out || out->name != "main" || out->volume != 7 || out->curve.size() != 3) {
        std::puts("deserialize failed");
        return 1;
    }
    auto bad = serivexa::json::deserialize<Settings>(R"({"name":"x","volume":"loud","curve":[]})");
    if (bad || bad.error().fieldPath != "/volume") {
        std::puts("error path failed");
        return 1;
    }
    std::printf("Serivexa %s (Axiontela %s): %s\n", serivexa::kSdkVersionString,
                serivexa::kAxiontelaVersionString, text->c_str());
    return 0;
}
