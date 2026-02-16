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

#ifndef LINUX_PIPEWIRE_H_
#define LINUX_PIPEWIRE_H_

#include <stdint.h>
#include <stddef.h>

// Forward declarations for PipeWire types to avoid hard header dependency during compilation
struct spa_dict;
struct spa_pod;
struct pw_properties;
struct pw_stream_events;
struct pw_main_loop;
struct pw_context;
struct pw_core;
struct pw_stream;
struct pw_buffer;

typedef struct pipewire_exports {
    void* lib;
    void (*pw_init)(int *argc, char **argv[]);
    struct pw_main_loop* (*pw_main_loop_new)(const struct spa_dict *props);
    void (*pw_main_loop_destroy)(struct pw_main_loop *loop);
    void (*pw_main_loop_run)(struct pw_main_loop *loop);
    void (*pw_main_loop_quit)(struct pw_main_loop *loop);
    struct pw_context* (*pw_context_new)(struct pw_main_loop *main_loop, struct pw_properties *props, size_t user_data_size);
    void (*pw_context_destroy)(struct pw_context *context);
    struct pw_core* (*pw_context_connect)(struct pw_context *context, struct pw_properties *props, size_t user_data_size);
    struct pw_stream* (*pw_stream_new_simple)(struct pw_main_loop *loop, const char *name, struct pw_properties *props, const struct pw_stream_events *events, void *data);
    void (*pw_stream_destroy)(struct pw_stream *stream);
    int (*pw_stream_connect)(struct pw_stream *stream, int direction, uint32_t target_id, uint32_t flags, const struct spa_pod **params, uint32_t n_params);
    struct pw_buffer* (*pw_stream_dequeue_buffer)(struct pw_stream *stream);
    int (*pw_stream_queue_buffer)(struct pw_stream *stream, struct pw_buffer *buffer);
} pipewire_exports;

int pw_client_init();
void pw_client_cleanup();
int pw_client_start_streaming(uint32_t node_id);
int pw_client_get_frame(void **data, int *width, int *height, int *stride, int *format);

#endif
