/*   
Copyright 2026 MeshCentral

Licensed under the Apache License, Version 2.0 (the "License");
you may not use this file except in compliance with the License.
You may obtain a copy of the License at

http://www.apache.org/licenses/LICENSE-2.0

Unless required by applicable law or agreed to in writing, software
distributed under the License is distributed on an "AS IS" BASIS,
WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
See the License for the specific language governing permissions and
limitations under the License.
*/

#include "linux_pipewire.h"
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <pthread.h>
#include <string.h>

static pipewire_exports pw_lib = {0};
static struct pw_main_loop *pw_loop = NULL;
static struct pw_context *pw_ctx = NULL;
static struct pw_core *pw_core = NULL;
static struct pw_stream *pw_stream = NULL;

static pthread_mutex_t frame_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t frame_cond = PTHREAD_COND_INITIALIZER;
static void *latest_frame_data = NULL;
static int frame_width = 0, frame_height = 0, frame_stride = 0, frame_format = 0;
static int frame_ready = 0;

extern FILE* logFile;
extern int SCREEN_WIDTH;
extern int SCREEN_HEIGHT;

struct spa_buffer {
    uint32_t n_metas;
    void *metas;
    uint32_t n_datas;
    struct {
        uint32_t type;
        uint32_t flags;
        int fd;
        uint32_t mapoffset;
        uint32_t maxsize;
        struct {
            uint32_t offset;
            uint32_t size;
            int32_t stride;
            int32_t flags;
        } *chunk;
        void *data;
    } *datas;
};

struct pw_buffer {
    struct spa_buffer *buffer;
    void *user_data;
    uint64_t size;
};

struct pw_stream_events {
	uint32_t version;
	void (*destroy) (void *data);
	void (*state_changed) (void *data, int old, int state, const char *error);
	void (*control_info) (void *data, uint32_t id, const void *control);
	void (*io_changed) (void *data, uint32_t id, void *area, uint32_t size);
	void (*param_changed) (void *data, uint32_t id, const void *param);
	void (*add_buffer) (void *data, struct pw_buffer *buffer);
	void (*remove_buffer) (void *data, struct pw_buffer *buffer);
	void (*process) (void *data);
	void (*drained) (void *data);
};

static void on_process(void *data) {
    struct pw_buffer *b;
    if ((b = pw_lib.pw_stream_dequeue_buffer(pw_stream)) == NULL) return;

    if (b->buffer->datas[0].data != NULL) {
        pthread_mutex_lock(&frame_mutex);
        
        if (frame_width != SCREEN_WIDTH || frame_height != SCREEN_HEIGHT) {
            if (latest_frame_data) free(latest_frame_data);
            latest_frame_data = malloc(SCREEN_WIDTH * SCREEN_HEIGHT * 4);
            frame_width = SCREEN_WIDTH;
            frame_height = SCREEN_HEIGHT;
            frame_stride = SCREEN_WIDTH * 4;
        }

        if (latest_frame_data) {
            memcpy(latest_frame_data, b->buffer->datas[0].data, frame_width * frame_height * 4);
            frame_ready = 1;
            pthread_cond_signal(&frame_cond);
        }
        
        pthread_mutex_unlock(&frame_mutex);
    }

    pw_lib.pw_stream_queue_buffer(pw_stream, b);
}

static void on_param_changed(void *data, uint32_t id, const void *param) {
    // TODO: Parse SPA pod to extract negotiated format
    // For now, we assume standard formats handled in linux_tile.c
    frame_format = 8; // Default to BGRx
}

static const struct pw_stream_events stream_events = {
    .version = 3,
    .process = on_process,
    .param_changed = on_param_changed,
};

int pw_client_init() {
    if (pw_lib.lib != NULL) return 1;

    char* override_path = getenv("MESHAGENT_PIPEWIRE_LIB");
    const char* lib_name = override_path ? override_path : "libpipewire-0.3.so.0";

    if (logFile) fprintf(logFile, "KVM: Loading PipeWire library (%s)...\n", lib_name);
    pw_lib.lib = dlopen(lib_name, RTLD_LAZY);

    if (!pw_lib.lib) {
        if (logFile) {
            fprintf(logFile, "KVM Error: Failed to load %s (%s)\n", lib_name, dlerror());
            if (!override_path) fprintf(logFile, "KVM Tip: Set MESHAGENT_PIPEWIRE_LIB to the full path of libpipewire-0.3.so.0 if it is in a non-standard location.\n");
        }
        return 0;
    }

    pw_lib.pw_init = dlsym(pw_lib.lib, "pw_init");
    pw_lib.pw_main_loop_new = dlsym(pw_lib.lib, "pw_main_loop_new");
    pw_lib.pw_main_loop_destroy = dlsym(pw_lib.lib, "pw_main_loop_destroy");
    pw_lib.pw_main_loop_run = dlsym(pw_lib.lib, "pw_main_loop_run");
    pw_lib.pw_main_loop_quit = dlsym(pw_lib.lib, "pw_main_loop_quit");
    pw_lib.pw_context_new = dlsym(pw_lib.lib, "pw_context_new");
    pw_lib.pw_context_destroy = dlsym(pw_lib.lib, "pw_context_destroy");
    pw_lib.pw_context_connect = dlsym(pw_lib.lib, "pw_context_connect");
    pw_lib.pw_stream_new_simple = dlsym(pw_lib.lib, "pw_stream_new_simple");
    pw_lib.pw_stream_destroy = dlsym(pw_lib.lib, "pw_stream_destroy");
    pw_lib.pw_stream_connect = dlsym(pw_lib.lib, "pw_stream_connect");
    pw_lib.pw_stream_dequeue_buffer = dlsym(pw_lib.lib, "pw_stream_dequeue_buffer");
    pw_lib.pw_stream_queue_buffer = dlsym(pw_lib.lib, "pw_stream_queue_buffer");

    pw_lib.pw_init(NULL, NULL);
    pw_loop = pw_lib.pw_main_loop_new(NULL);
    pw_ctx = pw_lib.pw_context_new(pw_loop, NULL, 0);
    pw_core = pw_lib.pw_context_connect(pw_ctx, NULL, 0);

    if (!pw_core) {
        pw_client_cleanup();
        return 0;
    }

    return 1;
}

void pw_client_cleanup() {
    if (pw_stream) pw_lib.pw_stream_destroy(pw_stream);
    if (pw_ctx) pw_lib.pw_context_destroy(pw_ctx);
    if (pw_loop) pw_lib.pw_main_loop_destroy(pw_loop);
    if (pw_lib.lib) dlclose(pw_lib.lib);
    if (latest_frame_data) free(latest_frame_data);
    pw_stream = NULL; pw_ctx = NULL; pw_loop = NULL; pw_lib.lib = NULL; latest_frame_data = NULL;
}

int pw_client_start_streaming(uint32_t node_id) {
    if (!pw_core) return 0;
    pw_stream = pw_lib.pw_stream_new_simple(pw_loop, "MeshCentral KVM", NULL, &stream_events, NULL);
    if (!pw_stream) return 0;
    pw_lib.pw_stream_connect(pw_stream, 0, node_id, (1 << 0) | (1 << 1), NULL, 0);
    pthread_t thread;
    pthread_create(&thread, NULL, (void*(*)(void*))pw_lib.pw_main_loop_run, pw_loop);
    pthread_detach(thread);
    return 1;
}

int pw_client_get_frame(void **data, int *width, int *height, int *stride, int *format) {
    pthread_mutex_lock(&frame_mutex);
    while (!frame_ready) {
        pthread_cond_wait(&frame_cond, &frame_mutex);
    }
    *data = latest_frame_data; *width = frame_width; *height = frame_height; *stride = frame_stride; *format = frame_format;
    frame_ready = 0;
    pthread_mutex_unlock(&frame_mutex);
    return 1;
}
