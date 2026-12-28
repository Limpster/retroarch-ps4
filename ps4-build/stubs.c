unsigned long long ZSTD_trace_decompress_begin(void*c){return 0;}
void ZSTD_trace_decompress_end(unsigned long long c,const void*t){}
unsigned long long ZSTD_trace_compress_begin(void*c){return 0;}
void ZSTD_trace_compress_end(unsigned long long c,const void*t){}
void pthread_set_name_np(void*t,const char*n){(void)t;(void)n;}
/* ScummVM asks FreeType for synthetic bold/oblique; its bundled build lacks them. */
__attribute__((weak)) void FT_GlyphSlot_Embolden(void*s){(void)s;}
__attribute__((weak)) void FT_GlyphSlot_Oblique(void*s){(void)s;}
/* No compiler-rt CPU detection: report baseline x86-64. */
__attribute__((weak)) struct { unsigned v, t, s, f[1]; } __cpu_model;
__attribute__((weak)) unsigned __cpu_features2[3];
__attribute__((weak)) int __cpu_indicator_init(void){return 0;}
__attribute__((weak)) int iopl(int l){(void)l;return -1;}
/* Thread-local destructors are not run; threads here live as long as the core. */
__attribute__((weak)) int __cxa_thread_atexit_impl(void(*d)(void*),void*o,void*h){(void)d;(void)o;(void)h;return 0;}
