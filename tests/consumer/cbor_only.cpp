#include <serivexa/cbor/Cbor.hpp>
int main() {
    serivexa::Object obj;
    obj.set("cbor", true);
    auto enc = serivexa::cbor::encode(serivexa::Value(std::move(obj)));
    if (!enc) return 1;
    auto dec = serivexa::cbor::decode(*enc);
    return (dec && dec->getObject()->find("cbor")->asBool() == true) ? 0 : 2;
}
