#ifdef __cplusplus
extern "C" {
#endif
typedef struct internal_s internal;
typedef struct { internal* in; } stream;
int init(stream*);
#ifdef __cplusplus
}
#endif
