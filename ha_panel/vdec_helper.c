#define _GNU_SOURCE
#include <arpa/inet.h>
#include <ctype.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <pthread.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#ifdef __ARM_NEON
#include <arm_neon.h>
#endif

#define MAX_SLOTS 16
static pthread_mutex_t g_vdec_mtx = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t g_vgs_mtx = PTHREAD_MUTEX_INITIALIZER;
static int g_orig_stdout = -1;
static int g_orig_stderr = -1;
static int g_devnull_fd = -1;

static void vdec_set_debug(bool on) {
    if (g_orig_stdout < 0) g_orig_stdout = dup(STDOUT_FILENO);
    if (g_orig_stderr < 0) g_orig_stderr = dup(STDERR_FILENO);
    if (g_devnull_fd < 0) g_devnull_fd = open("/dev/null", O_WRONLY);
    int out_fd = on ? g_orig_stdout : g_devnull_fd;
    int err_fd = on ? g_orig_stderr : g_devnull_fd;
    if (out_fd >= 0) dup2(out_fd, STDOUT_FILENO);
    if (err_fd >= 0) dup2(err_fd, STDERR_FILENO);
}

/* ==================== Minimal MD5 for RTSP Digest Auth ==================== */
typedef struct { uint32_t s[4]; uint32_t c[2]; uint8_t b[64]; } md5_ctx_t;
static const uint32_t MD5_K[64] = {
    0xd76aa478,0xe8c7b756,0x242070db,0xc1bdceee,0xf57c0faf,0x4787c62a,0xa8304613,0xfd469501,
    0x698098d8,0x8b44f7af,0xffff5bb1,0x895cd7be,0x6b901122,0xfd987193,0xa679438e,0x49b40821,
    0xf61e2562,0xc040b340,0x265e5a51,0xe9b6c7aa,0xd62f105d,0x02441453,0xd8a1e681,0xe7d3fbc8,
    0x21e1cde6,0xc33707d6,0xf4d50d87,0x455a14ed,0xa9e3e905,0xfcefa3f8,0x676f02d9,0x8d2a4c8a,
    0xfffa3942,0x8771f681,0x6d9d6122,0xfde5380c,0xa4beea44,0x4bdecfa9,0xf6bb4b60,0xbebfbc70,
    0x289b7ec6,0xeaa127fa,0xd4ef3085,0x04881d05,0xd9d4d039,0xe6db99e5,0x1fa27cf8,0xc4ac5665,
    0xf4292244,0x432aff97,0xab9423a7,0xfc93a039,0x655b59c3,0x8f0ccc92,0xffeff47d,0x85845dd1,
    0x6fa87e4f,0xfe2ce6e0,0xa3014314,0x4e0811a1,0xf7537e82,0xbd3af235,0x2ad7d2bb,0xeb86d391
};
static const uint32_t MD5_R[64] = {
    7,12,17,22,7,12,17,22,7,12,17,22,7,12,17,22,
    5,9,14,20,5,9,14,20,5,9,14,20,5,9,14,20,
    4,11,16,23,4,11,16,23,4,11,16,23,4,11,16,23,
    6,10,15,21,6,10,15,21,6,10,15,21,6,10,15,21
};
static void md5_tx(uint32_t s[4], const uint8_t b[64]) {
    uint32_t m[16], a = s[0], bv = s[1], c = s[2], d = s[3];
    for (int i = 0; i < 16; i++)
        m[i] = b[i*4] | (b[i*4+1]<<8) | (b[i*4+2]<<16) | ((uint32_t)b[i*4+3]<<24);
    for (int i = 0; i < 64; i++) {
        uint32_t f, g;
        if (i < 16)      { f = (bv & c) | ((~bv) & d); g = i; }
        else if (i < 32) { f = (d & bv) | ((~d) & c);  g = (5*i + 1) & 15; }
        else if (i < 48) { f = bv ^ c ^ d;             g = (3*i + 5) & 15; }
        else             { f = c ^ (bv | (~d));        g = (7*i) & 15; }
        uint32_t tmp = d, x = a + f + MD5_K[i] + m[g];
        d = c; c = bv; bv += (x << MD5_R[i]) | (x >> (32 - MD5_R[i])); a = tmp;
    }
    s[0] += a; s[1] += bv; s[2] += c; s[3] += d;
}
static void md5_hex(const char *in, char out[33]) {
    md5_ctx_t ctx = {{0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476}, {0, 0}, {0}};
    size_t len = strlen(in), idx = 0;
    uint64_t bits = (uint64_t)len * 8;
    for (size_t i = 0; i < len; i++) {
        ctx.b[idx++] = (uint8_t)in[i];
        if (idx == 64) { md5_tx(ctx.s, ctx.b); idx = 0; }
    }
    ctx.b[idx++] = 0x80;
    if (idx > 56) { while (idx < 64) ctx.b[idx++] = 0; md5_tx(ctx.s, ctx.b); idx = 0; }
    while (idx < 56) ctx.b[idx++] = 0;
    for (int i = 0; i < 8; i++) ctx.b[56 + i] = (uint8_t)(bits >> (i * 8));
    md5_tx(ctx.s, ctx.b);
    for (int i = 0; i < 4; i++)
        sprintf(out + i*8, "%02x%02x%02x%02x",
                ctx.s[i]&0xff, (ctx.s[i]>>8)&0xff, (ctx.s[i]>>16)&0xff, (ctx.s[i]>>24)&0xff);
}

/* ==================== libVideoDec.so ABI ==================== */
typedef struct {
    uint32_t codec;     /* 1=H264, 2=JPEG, 3=H265 */
    uint32_t mode;
    uint32_t width;
    uint32_t height;
    uint32_t vb_cnt;
    uint32_t buf_size;
} vdec_attr_t;

typedef struct {
    uint8_t *addr;
    uint32_t len;
} vdec_stream_t;

typedef struct {
    uint32_t width;
    uint32_t height;
    uint32_t crop_x;
    uint32_t crop_y;
    uint32_t crop_w;
    uint32_t crop_h;
    uint32_t pixel_fmt;
    uint32_t chn_hdl;
    uint32_t phy_y;
    uint32_t phy_uv;
    uint32_t phy_v;
    uint8_t *vir_y;
    uint8_t *vir_uv;
    uint32_t stride_y;
    uint32_t stride_uv;
    uint32_t pad[10];
} vdec_image_t;

typedef struct {
    uint8_t *addr;
    uint32_t len;
    uint64_t pts;
    int end_of_frame;
    int end_of_stream;
} fy_vdec_stream_t;

static int (*fn_VDEC_Init)(void);
static int (*fn_FY_MPI_SYS_Init)(void);
static int (*fn_VDEC_DeInit)(void);
static int (*fn_VDEC_CreateChn)(vdec_attr_t *attr);
static int (*fn_VDEC_DestroyChn)(int chn);
static int (*fn_VDEC_StartRecvStream)(int chn);
static int (*fn_VDEC_StopRecvStream)(int chn);
static int (*fn_VDEC_SendStream)(int chn, vdec_stream_t *st);
static int (*fn_FY_MPI_VDEC_SetDisplayMode)(int chn, int mode);
static int (*fn_FY_MPI_VDEC_SendStream)(int chn, const fy_vdec_stream_t *st, int timeout_ms);
static int (*fn_FY_MPI_VDEC_StopRecvStream)(int chn);
static int (*fn_FY_MPI_VDEC_ResetChn)(int chn);
static int (*fn_FY_MPI_VDEC_SetChnVBCnt)(int chn, int cnt);
static int (*fn_FY_MPI_VDEC_CreateChn)(int chn, const void *attr);
static int (*fn_FY_MPI_VDEC_DestroyChn)(int chn);
static int (*fn_FY_MPI_VDEC_StartRecvStream)(int chn);
static int (*fn_FY_MPI_VDEC_GetImage)(int chn, void *frame, int timeout_ms);
static int (*fn_FY_MPI_VDEC_ReleaseImage)(int chn, const void *frame);
static void *(*fn_FY_MPI_SYS_Mmap)(uint32_t phy, uint32_t size);
static int (*fn_FY_MPI_SYS_Munmap)(void *vir, uint32_t size);
static int (*fn_FY_MPI_SYS_MmzAlloc_Cached)(uint32_t *phy, void **vir, const char *mmb, const char *zone, uint32_t len);
static int (*fn_FY_MPI_SYS_MmzFree)(uint32_t phy, void *vir);
static int (*fn_FY_MPI_SYS_MmzFlushCache)(uint32_t phy, void *vir, uint32_t size);
static uint32_t (*fn_FY_MPI_VB_CreatePool)(uint32_t blk_sz, uint32_t blk_cnt, const char *mmz);
static int (*fn_FY_MPI_VB_DestroyPool)(uint32_t pool);
static uint32_t (*fn_FY_MPI_VB_GetBlock)(uint32_t pool, uint32_t blk_sz, const char *mmz);
static int (*fn_FY_MPI_VB_ReleaseBlock)(uint32_t blk);
static uint32_t (*fn_FY_MPI_VB_Handle2PhysAddr)(uint32_t blk);
static int (*fn_FY_MPI_VGS_BeginJob)(uint32_t *handle);
static int (*fn_FY_MPI_VGS_EndJob)(uint32_t handle);
static int (*fn_FY_MPI_VGS_CancelJob)(uint32_t handle);
static int (*fn_FY_MPI_VGS_AddScaleTask)(uint32_t handle, const void *task);

typedef struct {
    uint32_t magic;   /* 0x43414D31 'CAM1' */
    uint32_t seq;
    uint32_t width;
    uint32_t height;
    uint32_t stride;
    uint32_t reserved[3];
} cam_shm_hdr_t;

typedef struct {
    bool active;
    volatile int stop;
    char url[256];
    char shm_path[128];
    int out_w;
    int out_h;
    int vdec_chn;
    int sock_fd;
    void *shm;
    size_t shm_sz;
    pthread_t rx_th;
    pthread_t out_th;
} cam_slot_t;

static cam_slot_t g_slots[MAX_SLOTS];
static volatile sig_atomic_t g_quit = 0;
static void on_sig(int s) { (void)s; g_quit = 1; }

static int load_vdec(void) {
    void *h = dlopen("/system/user/lib/libVideoDec.so", RTLD_LAZY);
    if (!h) { fprintf(stderr, "dlopen failed: %s\n", dlerror()); return -1; }
    fn_VDEC_Init = dlsym(h, "VDEC_Init");
    fn_FY_MPI_SYS_Init = dlsym(h, "FY_MPI_SYS_Init");
    fn_VDEC_DeInit = dlsym(h, "VDEC_DeInit");
    fn_VDEC_CreateChn = dlsym(h, "VDEC_CreateChn");
    fn_VDEC_DestroyChn = dlsym(h, "VDEC_DestroyChn");
    fn_VDEC_StartRecvStream = dlsym(h, "VDEC_StartRecvStream");
    fn_VDEC_StopRecvStream = dlsym(h, "VDEC_StopRecvStream");
    fn_VDEC_SendStream = dlsym(h, "VDEC_SendStream");
    fn_FY_MPI_VDEC_SetDisplayMode = dlsym(h, "FY_MPI_VDEC_SetDisplayMode");
    fn_FY_MPI_VDEC_SendStream = dlsym(h, "FY_MPI_VDEC_SendStream");
    fn_FY_MPI_VDEC_StopRecvStream = dlsym(h, "FY_MPI_VDEC_StopRecvStream");
    fn_FY_MPI_VDEC_ResetChn = dlsym(h, "FY_MPI_VDEC_ResetChn");
    fn_FY_MPI_VDEC_SetChnVBCnt = dlsym(h, "FY_MPI_VDEC_SetChnVBCnt");
    fn_FY_MPI_VDEC_CreateChn = dlsym(h, "FY_MPI_VDEC_CreateChn");
    fn_FY_MPI_VDEC_DestroyChn = dlsym(h, "FY_MPI_VDEC_DestroyChn");
    fn_FY_MPI_VDEC_StartRecvStream = dlsym(h, "FY_MPI_VDEC_StartRecvStream");
    fn_FY_MPI_VDEC_GetImage = dlsym(h, "FY_MPI_VDEC_GetImage");
    fn_FY_MPI_VDEC_ReleaseImage = dlsym(h, "FY_MPI_VDEC_ReleaseImage");
    fn_FY_MPI_SYS_Mmap = dlsym(h, "FY_MPI_SYS_Mmap");
    fn_FY_MPI_SYS_Munmap = dlsym(h, "FY_MPI_SYS_Munmap");
    fn_FY_MPI_SYS_MmzAlloc_Cached = dlsym(h, "FY_MPI_SYS_MmzAlloc_Cached");
    fn_FY_MPI_SYS_MmzFree = dlsym(h, "FY_MPI_SYS_MmzFree");
    fn_FY_MPI_SYS_MmzFlushCache = dlsym(h, "FY_MPI_SYS_MmzFlushCache");
    fn_FY_MPI_VB_CreatePool = dlsym(h, "FY_MPI_VB_CreatePool");
    fn_FY_MPI_VB_DestroyPool = dlsym(h, "FY_MPI_VB_DestroyPool");
    fn_FY_MPI_VB_GetBlock = dlsym(h, "FY_MPI_VB_GetBlock");
    fn_FY_MPI_VB_ReleaseBlock = dlsym(h, "FY_MPI_VB_ReleaseBlock");
    fn_FY_MPI_VB_Handle2PhysAddr = dlsym(h, "FY_MPI_VB_Handle2PhysAddr");
    fn_FY_MPI_VGS_BeginJob = dlsym(h, "FY_MPI_VGS_BeginJob");
    fn_FY_MPI_VGS_EndJob = dlsym(h, "FY_MPI_VGS_EndJob");
    fn_FY_MPI_VGS_CancelJob = dlsym(h, "FY_MPI_VGS_CancelJob");
    fn_FY_MPI_VGS_AddScaleTask = dlsym(h, "FY_MPI_VGS_AddScaleTask");
    return (fn_VDEC_Init && fn_VDEC_CreateChn && fn_VDEC_SendStream && fn_FY_MPI_VDEC_GetImage) ? 0 : -1;
}

/* ==================== URL & RTSP Helpers ==================== */
static void url_decode(char *s) {
    char *d = s;
    while (*s) {
        if (s[0] == '%' && isxdigit((unsigned char)s[1]) && isxdigit((unsigned char)s[2])) {
            char hex[3] = {s[1], s[2], 0};
            *d++ = (char)strtol(hex, NULL, 16);
            s += 3;
        } else {
            *d++ = *s++;
        }
    }
    *d = '\0';
}

static int parse_rtsp_url(const char *url, char *user, char *pass,
                          char *host, int *port, char *path) {
    user[0] = pass[0] = host[0] = 0;
    *port = 554;
    strcpy(path, "/");
    if (strncmp(url, "rtsp://", 7) != 0) return -1;
    const char *p = url + 7;
    const char *slash = strchr(p, '/');
    const char *at = strchr(p, '@');
    if (at && (!slash || at < slash)) {
        char cred[128];
        size_t cl = (size_t)(at - p);
        if (cl >= sizeof(cred)) cl = sizeof(cred) - 1;
        memcpy(cred, p, cl); cred[cl] = 0;
        char *col = strchr(cred, ':');
        if (col) {
            *col = 0;
            snprintf(user, 64, "%s", cred);
            snprintf(pass, 64, "%s", col + 1);
            url_decode(user);
            url_decode(pass);
        } else {
            snprintf(user, 64, "%s", cred);
            url_decode(user);
        }
        p = at + 1;
    }
    size_t hl = slash ? (size_t)(slash - p) : strlen(p);
    char hp[128];
    if (hl >= sizeof(hp)) hl = sizeof(hp) - 1;
    memcpy(hp, p, hl); hp[hl] = 0;
    char *col = strchr(hp, ':');
    if (col) { *col = 0; *port = atoi(col + 1); }
    snprintf(host, 64, "%s", hp);
    if (slash) snprintf(path, 192, "%s", slash);
    return 0;
}

static int tcp_connect(const char *host, int port) {
    struct addrinfo hints = {0}, *res = NULL;
    char pstr[16];
    snprintf(pstr, sizeof(pstr), "%d", port);
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host, pstr, &hints, &res) != 0 || !res) return -1;
    int fd = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (fd >= 0) {
        struct timeval tv = {4, 0};
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
        int one = 1;
        setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
        if (connect(fd, res->ai_addr, res->ai_addrlen) != 0) { close(fd); fd = -1; }
    }
    freeaddrinfo(res);
    return fd;
}

static int read_exact(int fd, void *buf, size_t len, volatile int *stop) {
    size_t got = 0;
    uint8_t *p = buf;
    while (got < len && !*stop && !g_quit) {
        ssize_t n = recv(fd, p + got, len - got, 0);
        if (n < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) continue;
            return -1;
        }
        if (n == 0) return -1;
        got += (size_t)n;
    }
    return (got == len) ? 0 : -1;
}

static int rtsp_recv_resp(int fd, char *hdr, size_t hdr_sz, char *body, size_t body_sz, volatile int *stop) {
    size_t len = 0;
    while (len + 1 < hdr_sz && !*stop && !g_quit) {
        uint8_t b;
        if (recv(fd, &b, 1, 0) <= 0) return -1;
        if (len == 0 && b == '$') {
            uint8_t ch_len[3];
            if (read_exact(fd, ch_len, 3, stop) != 0) return -1;
            uint16_t plen = (uint16_t)((ch_len[1] << 8) | ch_len[2]);
            uint8_t *skip = malloc(plen);
            if (skip) { read_exact(fd, skip, plen, stop); free(skip); }
            continue;
        }
        hdr[len++] = (char)b;
        hdr[len] = 0;
        if (len >= 4 && strcmp(hdr + len - 4, "\r\n\r\n") == 0) break;
    }
    int clen = 0;
    char *cl = strcasestr(hdr, "Content-Length:");
    if (cl) clen = atoi(cl + 15);
    if (clen > 0 && body) {
        size_t rd = (size_t)clen < body_sz - 1 ? (size_t)clen : body_sz - 1;
        if (read_exact(fd, body, rd, stop) != 0) return -1;
        body[rd] = 0;
        for (int i = (int)rd; i < clen; i++) { uint8_t d; if (recv(fd, &d, 1, 0) <= 0) break; }
    } else if (body) {
        body[0] = 0;
    }
    int code = 0;
    sscanf(hdr, "RTSP/1.%*d %d", &code);
    return code;
}

static void build_digest(const char *user, const char *pass, const char *realm,
                         const char *nonce, const char *method, const char *uri,
                         char *out, size_t out_sz) {
    char a1[256], a2[256], h1[33], h2[33], comb[256], resp[33];
    snprintf(a1, sizeof(a1), "%s:%s:%s", user, realm, pass);
    snprintf(a2, sizeof(a2), "%s:%s", method, uri);
    md5_hex(a1, h1);
    md5_hex(a2, h2);
    snprintf(comb, sizeof(comb), "%s:%s:%s", h1, nonce, h2);
    md5_hex(comb, resp);
    snprintf(out, out_sz,
             "Authorization: Digest username=\"%s\", realm=\"%s\", nonce=\"%s\", uri=\"%s\", response=\"%s\"\r\n",
             user, realm, nonce, uri, resp);
}

static void extract_qstr(const char *hdr, const char *key, char *out, size_t sz) {
    out[0] = 0;
    const char *p = strstr(hdr, key);
    if (!p) return;
    p += strlen(key);
    if (*p == '"') p++;
    size_t i = 0;
    while (*p && *p != '"' && *p != ',' && *p != '\r' && i + 1 < sz) out[i++] = *p++;
    out[i] = 0;
}

static int rtsp_cmd(int fd, int cseq, const char *method, const char *uri,
                    const char *extra_hdr, const char *user, const char *pass,
                    char *realm, char *nonce, char *hdr, size_t hdr_sz,
                    char *body, size_t body_sz, volatile int *stop) {
    for (int attempt = 0; attempt < 2; attempt++) {
        char req[1024], auth[512] = "";
        if (realm[0] && nonce[0] && user[0]) {
            build_digest(user, pass, realm, nonce, method, uri, auth, sizeof(auth));
        }
        snprintf(req, sizeof(req),
                 "%s %s RTSP/1.0\r\nCSeq: %d\r\nUser-Agent: NX5Panel/1.0\r\n%s%s\r\n",
                 method, uri, cseq, auth, extra_hdr ? extra_hdr : "");
        if (send(fd, req, strlen(req), 0) <= 0) return -1;
        int code = rtsp_recv_resp(fd, hdr, hdr_sz, body, body_sz, stop);
        if (code == 401 && attempt == 0) {
            extract_qstr(hdr, "realm=", realm, 64);
            extract_qstr(hdr, "nonce=", nonce, 128);
            continue;
        }
        return code;
    }
    return -1;
}

/* ==================== NV12 -> BGRA8888 Fast Scaler ==================== */
static inline uint8_t clamp_u8(int v) {
    return (v < 0) ? 0 : (v > 255 ? 255 : (uint8_t)v);
}

static void convert_nv12_1to1_bgra(const uint8_t *y_buf, const uint8_t *uv_buf,
                                   int w, int h, int stride, uint8_t *dst) {
#ifdef __ARM_NEON
    uint8x8_t a8 = vdup_n_u8(0xFF);
    int16x8_t c16 = vdupq_n_s16(16);
    int16x8_t c128 = vdupq_n_s16(128);
    int16x4_t k298 = vdup_n_s16(298);
    int16x4_t k409 = vdup_n_s16(409);
    int16x4_t k100 = vdup_n_s16(100);
    int16x4_t k208 = vdup_n_s16(208);
    int16x4_t k516 = vdup_n_s16(516);
    int32x4_t k128_32 = vdupq_n_s32(128);
#endif
    for (int dy = 0; dy < h; dy++) {
        const uint8_t *yl = y_buf + dy * stride;
        const uint8_t *uvl = uv_buf + (dy >> 1) * stride;
        uint32_t *out = (uint32_t *)(dst + dy * w * 4);
        int dx = 0;
#ifdef __ARM_NEON
        for (; dx + 8 <= w; dx += 8) {
            uint8x8_t y8 = vld1_u8(yl + dx);
            /* Load 4 UV pairs for 8 Y pixels, then duplicate each U,V for pairs */
            uint8x8_t uv_raw = vld1_u8(uvl + dx);
            uint8x8x2_t uv_dup = vzip_u8(uv_raw, uv_raw);
            /* uv_dup.val[0] = {U0,U0,V0,V0,U1,U1,V1,V1}, wait: vuzp first */
            uint8x8x2_t sep = vuzp_u8(uv_raw, uv_raw);
            uint8x8_t u8 = vzip_u8(sep.val[0], sep.val[0]).val[0];
            uint8x8_t v8 = vzip_u8(sep.val[1], sep.val[1]).val[0];
            (void)uv_dup;

            int16x8_t c = vsubq_s16(vreinterpretq_s16_u16(vmovl_u8(y8)), c16);
            int16x8_t d = vsubq_s16(vreinterpretq_s16_u16(vmovl_u8(u8)), c128);
            int16x8_t e = vsubq_s16(vreinterpretq_s16_u16(vmovl_u8(v8)), c128);

            int16x4_t c_lo = vget_low_s16(c), c_hi = vget_high_s16(c);
            int16x4_t d_lo = vget_low_s16(d), d_hi = vget_high_s16(d);
            int16x4_t e_lo = vget_low_s16(e), e_hi = vget_high_s16(e);

            int32x4_t y_lo = vmlal_s16(k128_32, c_lo, k298);
            int32x4_t y_hi = vmlal_s16(k128_32, c_hi, k298);

            int32x4_t r_lo = vmlal_s16(y_lo, e_lo, k409);
            int32x4_t r_hi = vmlal_s16(y_hi, e_hi, k409);
            int32x4_t g_lo = vmlsl_s16(vmlsl_s16(y_lo, d_lo, k100), e_lo, k208);
            int32x4_t g_hi = vmlsl_s16(vmlsl_s16(y_hi, d_hi, k100), e_hi, k208);
            int32x4_t b_lo = vmlal_s16(y_lo, d_lo, k516);
            int32x4_t b_hi = vmlal_s16(y_hi, d_hi, k516);

            uint8x8_t r8 = vqmovn_u16(vcombine_u16(vqshrun_n_s32(r_lo, 8), vqshrun_n_s32(r_hi, 8)));
            uint8x8_t g8 = vqmovn_u16(vcombine_u16(vqshrun_n_s32(g_lo, 8), vqshrun_n_s32(g_hi, 8)));
            uint8x8_t b8 = vqmovn_u16(vcombine_u16(vqshrun_n_s32(b_lo, 8), vqshrun_n_s32(b_hi, 8)));

            uint8x8x4_t bgra = {{b8, g8, r8, a8}};
            vst4_u8((uint8_t *)(out + dx), bgra);
        }
#endif
        for (; dx < w; dx++) {
            int y = yl[dx];
            int u = uvl[(dx & ~1)] - 128;
            int v = uvl[(dx & ~1) + 1] - 128;
            int c = y - 16;
            int r = (298 * c + 409 * v + 128) >> 8;
            int g = (298 * c - 100 * u - 208 * v + 128) >> 8;
            int b = (298 * c + 516 * u + 128) >> 8;
            out[dx] = 0xFF000000U | ((uint32_t)clamp_u8(r) << 16) |
                      ((uint32_t)clamp_u8(g) << 8) | (uint32_t)clamp_u8(b);
        }
    }
}

static uint64_t now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)ts.tv_nsec / 1000000ULL;
}

static void *vdec_out_fn(void *arg) {
    cam_slot_t *sl = (cam_slot_t *)arg;
    cam_shm_hdr_t *hdr = (cam_shm_hdr_t *)sl->shm;
    uint8_t *px = (uint8_t *)sl->shm + sizeof(cam_shm_hdr_t);
    bool use_vgs = (fn_FY_MPI_VDEC_GetImage && fn_FY_MPI_VDEC_ReleaseImage &&
                    fn_FY_MPI_SYS_Munmap &&
                    fn_FY_MPI_VB_CreatePool && fn_FY_MPI_VB_DestroyPool &&
                    fn_FY_MPI_VB_GetBlock && fn_FY_MPI_VB_ReleaseBlock &&
                    fn_FY_MPI_VB_Handle2PhysAddr &&
                    fn_FY_MPI_VGS_BeginJob && fn_FY_MPI_VGS_EndJob && fn_FY_MPI_VGS_AddScaleTask);
    uint32_t vgs_pool = (uint32_t)-1, vgs_blk = (uint32_t)-1, vgs_phy = 0;
    void *vgs_vir = NULL;
    bool vgs_mmz_cached = false;
    uint32_t vgs_stride = (uint32_t)((sl->out_w + 15) & ~15);
    uint32_t vgs_sz = vgs_stride * (uint32_t)(sl->out_h + (sl->out_h >> 1));
    if (use_vgs) {
        if (fn_FY_MPI_SYS_MmzAlloc_Cached && fn_FY_MPI_SYS_MmzFree &&
            fn_FY_MPI_SYS_MmzAlloc_Cached(&vgs_phy, &vgs_vir, "vgs_out", NULL, vgs_sz) == 0 &&
            vgs_vir && vgs_phy) {
            vgs_mmz_cached = true;
        } else {
            vgs_pool = fn_FY_MPI_VB_CreatePool(vgs_sz, 1, NULL);
            if (vgs_pool != (uint32_t)-1) {
                vgs_blk = fn_FY_MPI_VB_GetBlock(vgs_pool, vgs_sz, NULL);
                if (vgs_blk != (uint32_t)-1) {
                    vgs_phy = fn_FY_MPI_VB_Handle2PhysAddr(vgs_blk);
                    vgs_vir = fn_FY_MPI_SYS_Mmap(vgs_phy, vgs_sz);
                }
            }
        }
        if (!vgs_vir || !vgs_phy) {
            fprintf(stderr, "vdec_helper: VB/VGS alloc(%u) failed\n", vgs_sz);
            use_vgs = false;
        }
    }
    hdr->reserved[1] = use_vgs ? 1U : 0U;
    while (use_vgs && !sl->stop && !g_quit) {
        uint8_t fy_frame[144];
        memset(fy_frame, 0, sizeof(fy_frame));
        if (fn_FY_MPI_VDEC_GetImage(sl->vdec_chn, fy_frame, 15) == 0) {
            uint32_t *fw = (uint32_t *)fy_frame;
            uint8_t task[312];
            memset(task, 0, sizeof(task));
            memcpy(task, fy_frame, 144);
            uint32_t *of = (uint32_t *)(task + 144);
            of[0] = (uint32_t)sl->out_w;
            of[1] = (uint32_t)sl->out_h;
            of[3] = fw[3] ? fw[3] : 10U;
            of[6] = vgs_phy;
            of[7] = vgs_phy + vgs_stride * (uint32_t)sl->out_h;
            of[12] = vgs_stride;
            of[13] = vgs_stride;

            uint32_t job = 0;
            uint64_t t0 = now_ms();
            pthread_mutex_lock(&g_vgs_mtx);
            int r = fn_FY_MPI_VGS_BeginJob(&job);
            if (r == 0) {
                r = fn_FY_MPI_VGS_AddScaleTask(job, task);
                if (r == 0) r = fn_FY_MPI_VGS_EndJob(job);
                else if (fn_FY_MPI_VGS_CancelJob) fn_FY_MPI_VGS_CancelJob(job);
            }
            pthread_mutex_unlock(&g_vgs_mtx);
            fn_FY_MPI_VDEC_ReleaseImage(sl->vdec_chn, fy_frame);
            if (r == 0) {
                if (vgs_mmz_cached && fn_FY_MPI_SYS_MmzFlushCache) {
                    fn_FY_MPI_SYS_MmzFlushCache(vgs_phy, vgs_vir, vgs_sz);
                }
                const uint8_t *vy = (const uint8_t *)vgs_vir;
                const uint8_t *vuv = vy + vgs_stride * (uint32_t)sl->out_h;
                size_t frame_sz = (size_t)hdr->reserved[0];
                uint8_t *dst = px + (hdr->seq & 1U) * frame_sz;
                convert_nv12_1to1_bgra(vy, vuv, sl->out_w, sl->out_h, (int)vgs_stride, dst);
                __sync_synchronize();
                hdr->seq++;
                if (hdr->seq == 1 || hdr->seq == 20) {
                    fprintf(stderr, "vdec_helper: VGS chn=%d %dx%d seq=%u took %llums\n",
                            sl->vdec_chn, sl->out_w, sl->out_h, hdr->seq,
                            (unsigned long long)(now_ms() - t0));
                }
            } else {
                fprintf(stderr, "vdec_helper: VGS failed (%#x)\n", r);
            }
        }
    }
    if (vgs_mmz_cached) {
        if (vgs_vir && vgs_phy) fn_FY_MPI_SYS_MmzFree(vgs_phy, vgs_vir);
    } else {
        if (vgs_vir) fn_FY_MPI_SYS_Munmap(vgs_vir, vgs_sz);
        if (vgs_blk != (uint32_t)-1) fn_FY_MPI_VB_ReleaseBlock(vgs_blk);
        if (vgs_pool != (uint32_t)-1) fn_FY_MPI_VB_DestroyPool(vgs_pool);
    }
    return NULL;
}

static void *rtsp_rx_fn(void *arg) {
    cam_slot_t *sl = (cam_slot_t *)arg;
    char user[64], pass[64], host[64], path[192];
    int port = 554;
    if (parse_rtsp_url(sl->url, user, pass, host, &port, path) != 0) return NULL;
    char clean_uri[256];
    snprintf(clean_uri, sizeof(clean_uri), "rtsp://%s:%d%s", host, port, path);

    int fd = tcp_connect(host, port);
    if (fd < 0) return NULL;
    struct timeval rtv = {0, 500000};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &rtv, sizeof(rtv));
    sl->sock_fd = fd;

    char hdr[2048], body[4096], realm[64] = "", nonce[128] = "", sess[64] = "";
    int cseq = 1;
    rtsp_cmd(fd, cseq++, "OPTIONS", clean_uri, NULL, user, pass, realm, nonce, hdr, sizeof(hdr), body, sizeof(body), &sl->stop);
    int code = rtsp_cmd(fd, cseq++, "DESCRIBE", clean_uri, "Accept: application/sdp\r\n",
                        user, pass, realm, nonce, hdr, sizeof(hdr), body, sizeof(body), &sl->stop);
    if (code != 200) {
        fprintf(stderr, "vdec_helper: DESCRIBE failed (%d) for %s\n", code, clean_uri);
        close(fd); sl->sock_fd = -1; return NULL;
    }

    int codec = (strcasestr(body, "H265") || strcasestr(body, "HEVC")) ? 3 : 1;
    fprintf(stderr, "vdec_helper: %s codec=%d\n", clean_uri, codec);
    char track[256];
    snprintf(track, sizeof(track), "%s", clean_uri);
    const char *mvid = strstr(body, "m=video");
    if (mvid) {
        const char *ctl = strstr(mvid, "a=control:");
        if (ctl) {
            ctl += 10;
            char tr[128]; size_t i = 0;
            while (*ctl && *ctl != '\r' && *ctl != '\n' && i + 1 < sizeof(tr)) tr[i++] = *ctl++;
            tr[i] = 0;
            if (strncmp(tr, "rtsp://", 7) == 0) snprintf(track, sizeof(track), "%s", tr);
            else if (strcmp(tr, "*") != 0) snprintf(track, sizeof(track), "%s/%s", clean_uri, tr);
        }
    }

    code = rtsp_cmd(fd, cseq++, "SETUP", track,
                    "Transport: RTP/AVP/TCP;unicast;interleaved=0-1\r\n",
                    user, pass, realm, nonce, hdr, sizeof(hdr), body, sizeof(body), &sl->stop);
    if (code != 200) { close(fd); sl->sock_fd = -1; return NULL; }
    char *sp = strcasestr(hdr, "Session:");
    if (sp) {
        sp += 8; while (*sp == ' ') sp++;
        size_t i = 0;
        while (*sp && *sp != ';' && *sp != '\r' && *sp != '\n' && i + 1 < sizeof(sess)) sess[i++] = *sp++;
        sess[i] = 0;
    }

    int slot_idx = (int)(sl - g_slots);
    int active_cnt = 0;
    for (int i = 0; i < MAX_SLOTS; i++) if (g_slots[i].active) active_cnt++;
    int vb_cnt = (active_cnt <= 4) ? 5 : (active_cnt <= 8 ? 3 : 2);
    uint32_t pic_w = 768U;
    uint32_t pic_h = 576U;
    uint32_t buf_sz = (active_cnt > 8) ? 131072U : 262144U;
    pthread_mutex_lock(&g_vdec_mtx);
    if (fn_FY_MPI_VDEC_SetChnVBCnt && fn_FY_MPI_VDEC_CreateChn &&
        fn_FY_MPI_VDEC_DestroyChn && fn_FY_MPI_VDEC_StartRecvStream) {
        int vb_ret = fn_FY_MPI_VDEC_SetChnVBCnt(slot_idx, vb_cnt);
        uint32_t mpi_attr[8] = {
            (codec == 3) ? 265U : 96U,
            buf_sz, 5U, pic_w, pic_h, 2U, 1U, 0U
        };
        int cr = fn_FY_MPI_VDEC_CreateChn(slot_idx, mpi_attr);
        int sr = (cr == 0) ? fn_FY_MPI_VDEC_StartRecvStream(slot_idx) : -1;
        if (cr == 0 && fn_FY_MPI_VDEC_SetDisplayMode) fn_FY_MPI_VDEC_SetDisplayMode(slot_idx, 1);
        sl->vdec_chn = (cr == 0 && sr == 0) ? slot_idx : -1;
        fprintf(stderr, "vdec_helper: chn=%d %ux%u VB=%d -> vb=%d cr=%#x sr=%#x\n",
                slot_idx, pic_w, pic_h, vb_cnt, vb_ret, cr, sr);
    } else {
        vdec_attr_t attr = {(uint32_t)codec, 0, pic_w, pic_h, (uint32_t)vb_cnt, buf_sz};
        sl->vdec_chn = fn_VDEC_CreateChn(&attr);
        if (sl->vdec_chn >= 0) fn_VDEC_StartRecvStream(sl->vdec_chn);
    }
    pthread_mutex_unlock(&g_vdec_mtx);
    if (sl->vdec_chn < 0) { close(fd); sl->sock_fd = -1; return NULL; }
    pthread_create(&sl->out_th, NULL, vdec_out_fn, sl);

    char play_hdr[128];
    snprintf(play_hdr, sizeof(play_hdr), "Session: %s\r\nRange: npt=0.000-\r\n", sess);
    rtsp_cmd(fd, cseq++, "PLAY", clean_uri, play_hdr, user, pass, realm, nonce, hdr, sizeof(hdr), body, sizeof(body), &sl->stop);

    uint8_t *nalu = malloc(1024 * 1024);
    uint8_t *rtp = malloc(65536);
    size_t au_len = 0;
    size_t fu_len = 0;
    bool got_idr = false;

    while (!sl->stop && !g_quit && nalu && rtp) {
        uint8_t ihdr[4];
        if (read_exact(fd, ihdr, 4, &sl->stop) != 0) break;
        if (ihdr[0] != '$') break;
        uint16_t plen = (uint16_t)((ihdr[2] << 8) | ihdr[3]);
        if (read_exact(fd, rtp, plen, &sl->stop) != 0) break;
        if (ihdr[1] != 0 || plen < 12) continue;

        int marker = (rtp[1] >> 7) & 1;
        int has_pad = (rtp[0] >> 5) & 1;
        int has_ext = (rtp[0] >> 4) & 1;
        int cc = rtp[0] & 0xF;
        size_t off = 12 + (size_t)cc * 4;
        if (has_ext && off + 4 <= plen) {
            uint16_t elen = (uint16_t)((rtp[off + 2] << 8) | rtp[off + 3]);
            off += 4 + (size_t)elen * 4;
        }
        size_t end = plen;
        if (has_pad && end > off) end -= rtp[end - 1];
        if (off >= end) continue;

        const uint8_t *pay = rtp + off;
        size_t pay_len = end - off;
        int nalu_done = 0;

        if (codec == 1) {
            uint8_t nt = pay[0] & 0x1F;
            if (nt >= 1 && nt <= 23) {
                if (au_len + 4 + pay_len < 1024 * 1024) {
                    nalu[au_len++] = 0; nalu[au_len++] = 0; nalu[au_len++] = 0; nalu[au_len++] = 1;
                    memcpy(nalu + au_len, pay, pay_len);
                    au_len += pay_len;
                }
                nalu_done = 1;
            } else if (nt == 24) {
                size_t p = 1;
                while (p + 2 <= pay_len) {
                    uint16_t nl = (uint16_t)((pay[p] << 8) | pay[p + 1]); p += 2;
                    if (p + nl > pay_len) break;
                    if (au_len + 4 + nl < 1024 * 1024) {
                        nalu[au_len++] = 0; nalu[au_len++] = 0; nalu[au_len++] = 0; nalu[au_len++] = 1;
                        memcpy(nalu + au_len, pay + p, nl);
                        au_len += nl;
                    }
                    p += nl;
                }
                nalu_done = 1;
            } else if (nt == 28 && pay_len >= 2) {
                uint8_t fu_ind = pay[0], fu_hdr = pay[1];
                int s = (fu_hdr >> 7) & 1, e = (fu_hdr >> 6) & 1;
                if (s && au_len + 5 < 1024 * 1024) {
                    fu_len = au_len;
                    nalu[fu_len++] = 0; nalu[fu_len++] = 0; nalu[fu_len++] = 0; nalu[fu_len++] = 1;
                    nalu[fu_len++] = (fu_ind & 0xE0) | (fu_hdr & 0x1F);
                }
                if (fu_len > au_len && fu_len + pay_len - 2 < 1024 * 1024) {
                    memcpy(nalu + fu_len, pay + 2, pay_len - 2);
                    fu_len += pay_len - 2;
                }
                if (e && fu_len > au_len) {
                    au_len = fu_len;
                    fu_len = 0;
                    nalu_done = 1;
                }
            }
        } else {
            uint8_t nt = (pay[0] >> 1) & 0x3F;
            if (nt < 48) {
                if (au_len + 4 + pay_len < 1024 * 1024) {
                    nalu[au_len++] = 0; nalu[au_len++] = 0; nalu[au_len++] = 0; nalu[au_len++] = 1;
                    memcpy(nalu + au_len, pay, pay_len);
                    au_len += pay_len;
                }
                nalu_done = 1;
            } else if (nt == 49 && pay_len >= 3) {
                uint8_t fu_hdr = pay[2];
                int s = (fu_hdr >> 7) & 1, e = (fu_hdr >> 6) & 1;
                if (s && au_len + 6 < 1024 * 1024) {
                    fu_len = au_len;
                    nalu[fu_len++] = 0; nalu[fu_len++] = 0; nalu[fu_len++] = 0; nalu[fu_len++] = 1;
                    nalu[fu_len++] = (pay[0] & 0x81) | ((fu_hdr & 0x3F) << 1);
                    nalu[fu_len++] = pay[1];
                }
                if (fu_len > au_len && fu_len + pay_len - 3 < 1024 * 1024) {
                    memcpy(nalu + fu_len, pay + 3, pay_len - 3);
                    fu_len += pay_len - 3;
                }
                if (e && fu_len > au_len) {
                    au_len = fu_len;
                    fu_len = 0;
                    nalu_done = 1;
                }
            }
        }

        if (((nalu_done && marker) || au_len > 768 * 1024) && au_len > 4) {
            if (!got_idr) {
                uint8_t nt0 = (codec == 1) ? (nalu[4] & 0x1F) : ((nalu[4] >> 1) & 0x3F);
                if ((codec == 1 && (nt0 == 7 || nt0 == 5)) ||
                    (codec == 3 && (nt0 == 32 || nt0 == 19 || nt0 == 20))) {
                    got_idr = true;
                }
            }
            if (got_idr) {
                if (fn_FY_MPI_VDEC_SendStream) {
                    fy_vdec_stream_t fst = {nalu, (uint32_t)au_len, 0, 1, 0};
                    for (int tries = 0; tries < 60 && !sl->stop && !g_quit; tries++) {
                        if (fn_FY_MPI_VDEC_SendStream(sl->vdec_chn, &fst, 50) == 0) break;
                    }
                } else {
                    vdec_stream_t st = {nalu, (uint32_t)au_len};
                    if (!fn_VDEC_SendStream(sl->vdec_chn, &st) && !sl->stop && !g_quit) {
                        usleep(5000);
                        if (!sl->stop && !g_quit) fn_VDEC_SendStream(sl->vdec_chn, &st);
                    }
                }
            }
            au_len = 0;
        }
    }

    free(nalu);
    free(rtp);
    sl->stop = 1;
    fprintf(stderr, "vdec_helper: chn=%d joining out_th\n", sl->vdec_chn);
    pthread_join(sl->out_th, NULL);
    fprintf(stderr, "vdec_helper: chn=%d destroying\n", sl->vdec_chn);
    pthread_mutex_lock(&g_vdec_mtx);
    if (fn_FY_MPI_VDEC_StopRecvStream) fn_FY_MPI_VDEC_StopRecvStream(sl->vdec_chn);
    else fn_VDEC_StopRecvStream(sl->vdec_chn);
    if (fn_FY_MPI_VDEC_ResetChn) fn_FY_MPI_VDEC_ResetChn(sl->vdec_chn);
    if (fn_FY_MPI_VDEC_DestroyChn) fn_FY_MPI_VDEC_DestroyChn(sl->vdec_chn);
    else fn_VDEC_DestroyChn(sl->vdec_chn);
    pthread_mutex_unlock(&g_vdec_mtx);
    fprintf(stderr, "vdec_helper: chn=%d destroyed\n", sl->vdec_chn);
    sl->vdec_chn = -1;
    if (sl->sock_fd >= 0) { close(sl->sock_fd); sl->sock_fd = -1; }
    return NULL;
}

static void stop_slot(int idx) {
    if (idx < 0 || idx >= MAX_SLOTS || !g_slots[idx].active) return;
    cam_slot_t *sl = &g_slots[idx];
    fprintf(stderr, "vdec_helper: stop_slot(%d) begin chn=%d\n", idx, sl->vdec_chn);
    sl->stop = 1;
    if (sl->sock_fd >= 0) shutdown(sl->sock_fd, SHUT_RDWR);
    pthread_join(sl->rx_th, NULL);
    fprintf(stderr, "vdec_helper: stop_slot(%d) joined rx_th\n", idx);
    if (sl->shm && sl->shm != MAP_FAILED) munmap(sl->shm, sl->shm_sz);
    sl->shm = NULL;
    sl->active = false;
}

static void start_slot(int idx, const char *url, const char *shm_path, int w, int h) {
    if (idx < 0 || idx >= MAX_SLOTS) return;
    stop_slot(idx);
    cam_slot_t *sl = &g_slots[idx];
    memset(sl, 0, sizeof(*sl));
    sl->vdec_chn = -1;
    sl->sock_fd = -1;
    snprintf(sl->url, sizeof(sl->url), "%s", url);
    snprintf(sl->shm_path, sizeof(sl->shm_path), "%s", shm_path);
    sl->out_w = (w >= 64) ? w : 300;
    sl->out_h = (h >= 64) ? h : 168;

    size_t frame_sz = (size_t)sl->out_w * (size_t)sl->out_h * 4;
    sl->shm_sz = sizeof(cam_shm_hdr_t) + 2 * frame_sz;
    char tmp_path[160];
    snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", sl->shm_path);
    int sfd = open(tmp_path, O_CREAT | O_RDWR | O_TRUNC, 0666);
    if (sfd < 0 || ftruncate(sfd, (off_t)sl->shm_sz) != 0) {
        if (sfd >= 0) close(sfd);
        unlink(tmp_path);
        return;
    }
    sl->shm = mmap(NULL, sl->shm_sz, PROT_READ | PROT_WRITE, MAP_SHARED, sfd, 0);
    close(sfd);
    if (sl->shm == MAP_FAILED) { sl->shm = NULL; unlink(tmp_path); return; }

    cam_shm_hdr_t *hdr = (cam_shm_hdr_t *)sl->shm;
    hdr->magic = 0x43414D31U;
    hdr->seq = 0;
    hdr->width = (uint32_t)sl->out_w;
    hdr->height = (uint32_t)sl->out_h;
    hdr->stride = (uint32_t)(sl->out_w * 4);
    hdr->reserved[0] = (uint32_t)frame_sz;
    rename(tmp_path, sl->shm_path);

    sl->active = true;
    pthread_create(&sl->rx_th, NULL, rtsp_rx_fn, sl);
}

static int probe_sdp(const char *url) {
    char user[64], pass[64], host[64], path[192];
    int port = 554;
    if (parse_rtsp_url(url, user, pass, host, &port, path) != 0) return 1;
    char clean_uri[256];
    snprintf(clean_uri, sizeof(clean_uri), "rtsp://%s:%d%s", host, port, path);
    int fd = tcp_connect(host, port);
    if (fd < 0) { fprintf(stderr, "connect failed\n"); return 1; }
    volatile int stop = 0;
    char hdr[2048], body[4096], realm[64] = "", nonce[128] = "";
    int code = rtsp_cmd(fd, 1, "DESCRIBE", clean_uri, "Accept: application/sdp\r\n",
                        user, pass, realm, nonce, hdr, sizeof(hdr), body, sizeof(body), &stop);
    fprintf(stderr, "DESCRIBE %d\n%s\n", code, body);
    close(fd);
    return 0;
}

int main(int argc, char **argv) {
    signal(SIGTERM, on_sig);
    signal(SIGINT, on_sig);
    signal(SIGPIPE, SIG_IGN);

    if (argc >= 3 && strcmp(argv[1], "--sdp") == 0) {
        return probe_sdp(argv[2]);
    }

    if (load_vdec() != 0) return 1;
    if (!fn_VDEC_Init()) { fprintf(stderr, "VDEC_Init failed\n"); return 1; }
    if (fn_FY_MPI_SYS_Init) fn_FY_MPI_SYS_Init();
    printf("READY\n");
    fflush(stdout);
    const char *env_dbg = getenv("VDEC_DEBUG");
    vdec_set_debug(env_dbg && atoi(env_dbg) > 0);

    char line[512];
    while (!g_quit && fgets(line, sizeof(line), stdin)) {
        if (strncmp(line, "DEBUG ", 6) == 0) {
            vdec_set_debug(atoi(line + 6) > 0);
        } else if (strncmp(line, "STOPALL", 7) == 0) {
            fprintf(stderr, "vdec_helper: STOPALL\n");
            for (int i = 0; i < MAX_SLOTS; i++) stop_slot(i);
        } else if (strncmp(line, "STOP ", 5) == 0) {
            stop_slot(atoi(line + 5));
        } else if (strncmp(line, "PLAY ", 5) == 0) {
            int idx = -1, w = 300, h = 168;
            char url[256] = "", shm[128] = "";
            if (sscanf(line + 5, "%d %255s %127s %d %d", &idx, url, shm, &w, &h) == 5) {
                fprintf(stderr, "vdec_helper: PLAY slot=%d %dx%d -> %s\n", idx, w, h, shm);
                start_slot(idx, url, shm, w, h);
            }
        }
    }

    for (int i = 0; i < MAX_SLOTS; i++) stop_slot(i);
    fn_VDEC_DeInit();
    return 0;
}
