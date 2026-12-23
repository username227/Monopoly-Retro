#include "pascal_runtime_reference.hpp"
#include <cassert>
#include <iostream>
#include <limits>
using namespace pascal_reference;

// Separate 16-bit limb oracle based on the observed multiply/add decomposition.
// Checks the arithmetic identity, not binary execution.
static uint32_t limb_step(uint32_t state) {
    const uint32_t lo=state&0xffff, hi=state>>16;
    const uint32_t p=lo*0x8405u;
    const uint32_t low_with_carry=(p&0xffff)+1;
    const uint32_t upper=(p>>16)+(lo*0x0808u)+(hi*0x8405u)+(low_with_carry>>16);
    return (upper<<16)|(low_with_carry&0xffff);
}
static uint16_t limb_bound(uint32_t state, uint16_t n) {
    const uint32_t p=(state&0xffff)*uint32_t(n);
    const uint32_t q=(state>>16)*uint32_t(n);
    return uint16_t((q+(p>>16))>>16);
}
int main() {
    uint32_t s=0;
    assert(advance(s)==1);
    assert(advance(s)==0x08088406u);
    for (uint32_t seed : {0u,1u,0xffffu,0x10000u,0x80000000u,0xffffffffu,0x12345678u}) {
        uint32_t actual=seed, expected=seed;
        for(unsigned i=0;i<10000;++i) {
            uint16_t n=uint16_t(i*109u);
            expected=limb_step(expected);
            auto result=bounded(actual,n);
            assert(actual==expected);
            assert(result==limb_bound(expected,n));
            assert(n ? result<n : result==0);
        }
    }
    s=17;
    const auto expected=limb_step(s);
    assert(bounded(s,0)==0 && s==expected);
    assert(time_seed(0x1234,0x5678)==0x56781234u);
    assert(copy("abc",0,2)=="ab");
    assert(copy("abc",2,-1).empty());
    assert(copy("abc",4,1).empty());
    assert(concat(std::string(254,'x'),"ab").size()==255);
    assert(insert("XY","abc",2,255)=="aXYbc");
    assert(insert("XY","abc",0,4)=="XYab");
    assert(insert("XY","abc",99,255)=="abcXY");
    assert(erase("abcde",2,2)=="ade");
    assert(erase("abc",0,2)=="abc");
    assert(erase("abc",2,32767)=="a");
    assert(pos("","abc")==0 && pos("bc","abc")==2 && pos("z","abc")==0);
    assert(upcase('a')=='A' && upcase(0xe1)==0xe1);
    // Hand-derived exact Real48 encodings.
    assert((from_int(1)==Real48{129,0,0,0,0,0}));
    assert((from_int(-1)==Real48{129,0,0,0,0,128}));
    assert((from_int(3)==Real48{130,0,0,0,0,64}));
    assert(decode(Real48{128,0,0,0,0,0})==0.5);
    assert(to_int(Real48{128,0,0,0,0,0},true)==1);
    assert(to_int(Real48{128,0,0,0,0,128},true)==-1);
    assert(to_int(Real48{128,0,0,0,0,128},false)==0);
    assert(!to_int(Real48{160,0,0,0,0,0},false)); // +2^31
    assert(to_int(Real48{160,0,0,0,0,128},false)==std::numeric_limits<int32_t>::min());
    for (int32_t n : {std::numeric_limits<int32_t>::min(),-1234567,-1,0,1,1234567,std::numeric_limits<int32_t>::max()}) {
        assert(decode(from_int(n))==double(n));
        assert(to_int(from_int(n),false)==n);
        assert(to_int(from_int(n),true)==n);
    }
    for(int32_t n=-65536;n<=65536;n+=17) assert(decode(from_int(n))==double(n));
    std::cout<<"PASS: 70,000 bounded RNG arithmetic comparisons; short-string and Real48 encoding/conversion tests\n";
}
