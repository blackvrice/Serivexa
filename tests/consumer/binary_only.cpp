#include <serivexa/binary/Binary.hpp>
int main() {
    serivexa::Object obj;
    obj.set("k", serivexa::i64{7});
    auto enc = serivexa::binary::encode(serivexa::Value(std::move(obj)));
    if (!enc) return 1;
    auto dec = serivexa::binary::decode(*enc);
    return (dec && dec->value.getObject()->find("k")->asInt() == 7) ? 0 : 2;
}
