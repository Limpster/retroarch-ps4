unsigned long long ZSTD_trace_decompress_begin(void*c){return 0;}
void ZSTD_trace_decompress_end(unsigned long long c,const void*t){}
unsigned long long ZSTD_trace_compress_begin(void*c){return 0;}
void ZSTD_trace_compress_end(unsigned long long c,const void*t){}
void pthread_set_name_np(void*t,const char*n){(void)t;(void)n;}
