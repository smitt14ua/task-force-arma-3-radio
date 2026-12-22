#include "utilities/simd.hpp"
#include "containers/SampleBuffer.hpp" //CAN_USE_SSE_ON
#include <Windows.h>

void shortFloatMultEx(short * data, size_t elementCount, __m128 multPack) {//#TODO use in gain and ILD for ILD multPack is {left,right,left,right}

    /*
    Thanks GCC!
    https://godbolt.org/#g:!((g:!((g:!((h:codeEditor,i:(j:1,source:'%23include+%3Calgorithm%3E%0Ashort+square(int+num)+%7B%0A++++short+samples%5B4096%5D%3B%0A%0A++++for+(size_t+i+%3D+0%3B+i+%3C+4096%3B+i%2B%2B)+samples%5Bi%5D+%3D+static_cast%3Cshort%3E(samples%5Bi%5D+*+0.999f)%3B%0A+++//std::transform(samples,+samples%2B4096,+samples,+%5B%5D(auto+samp)+%7Breturn+samp+*+0.999f%3B+%7D)%3B%0A++++return+samples%5B777%5D%3B%0A%7D'),l:'5',n:'0',o:'C%2B%2B+source+%231',t:'0')),k:50,l:'4',n:'0',o:'',s:0,t:'0'),(g:!((h:compiler,i:(compiler:g7snapshot,filters:(b:'0',commentOnly:'0',directives:'0',intel:'0'),options:'-O3',source:1),l:'5',n:'0',o:'x86-64+gcc+7+(snapshot)+(Editor+%231,+Compiler+%231)',t:'0')),k:50,l:'4',n:'0',o:'',s:0,t:'0')),l:'2',n:'0',o:'',t:'0')),version:4
    */

#ifdef _DEBUG
    if (!(CAN_USE_SSE_ON(data)) || elementCount % 8) __debugbreak();
#endif

    //Clamp in float before the conversion: cvttps returns INT_MIN for values beyond int32 (and NaN),
    //which would saturate to the wrong sign. In-range values are truncated exactly as before.
    const __m128 maxShort = _mm_set1_ps(32767.f);
    const __m128 minShort = _mm_set1_ps(-32768.f);
    const auto clampToShort = [&](__m128 v) {
        v = _mm_and_ps(v, _mm_cmpord_ps(v, v)); //NaN -> 0
        return _mm_max_ps(_mm_min_ps(v, maxShort), minShort);
    };
    for (size_t i = 0; i < elementCount; i += 8) {
        const __m128i zero = _mm_setzero_si128();
        const __m128i in = _mm_load_si128(reinterpret_cast<__m128i*>(data + i));
        const __m128i sign = _mm_cmpgt_epi16(zero, in);
        //sign extend to int32
        const __m128i lo = _mm_unpacklo_epi16(in, sign);
        const __m128i hi = _mm_unpackhi_epi16(in, sign);
        const __m128 loF = clampToShort(_mm_mul_ps(_mm_cvtepi32_ps(lo), multPack));
        const __m128 hiF = clampToShort(_mm_mul_ps(_mm_cvtepi32_ps(hi), multPack));
        //Saturating pack (the old unpack sequence truncated int32 to int16, so clipping wrapped around)
        _mm_store_si128(reinterpret_cast<__m128i*>(data + i), _mm_packs_epi32(_mm_cvttps_epi32(loF), _mm_cvttps_epi32(hiF)));
    }
}
