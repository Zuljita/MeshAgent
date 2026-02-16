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
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

extern FILE *logFile;
extern int SCREEN_WIDTH;
extern int SCREEN_HEIGHT;

typedef struct spa_data_chunk
{
	uint32_t offset;
	uint32_t size;
	int32_t stride;
	int32_t flags;
} spa_data_chunk;

typedef struct spa_data
{
	uint32_t type;
	uint32_t flags;
	int fd;
	uint32_t mapoffset;
	uint32_t maxsize;
	spa_data_chunk *chunk;
	void *data;
} spa_data;

typedef struct spa_buffer
{
	uint32_t n_metas;
	void *metas;
	uint32_t n_datas;
	spa_data *datas;
} spa_buffer;

typedef struct pw_buffer_internal
{
	spa_buffer *buffer;
	void *user_data;
	uint64_t size;
} pw_buffer_internal;

struct pw_stream_events
{
	uint32_t version;
	void (*destroy)(void *data);
	void (*state_changed)(void *data, int old, int state, const char *error);
	void (*control_info)(void *data, uint32_t id, const void *control);
	void (*io_changed)(void *data, uint32_t id, void *area, uint32_t size);
	void (*param_changed)(void *data, uint32_t id, const void *param);
	void (*add_buffer)(void *data, struct pw_buffer *buffer);
	void (*remove_buffer)(void *data, struct pw_buffer *buffer);
	void (*process)(void *data);
	void (*drained)(void *data);
};

static pipewire_exports pw_lib = { 0 };
static struct pw_main_loop *pw_loop = NULL;
static struct pw_context *pw_ctx = NULL;
static struct pw_core *pw_core = NULL;
static struct pw_stream *pw_stream = NULL;
static pthread_t pw_thread = 0;

static pthread_mutex_t frame_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t frame_cond = PTHREAD_COND_INITIALIZER;
static void *latest_frame_data = NULL;
static size_t latest_frame_capacity = 0;
static int frame_width = 0;
static int frame_height = 0;
static int frame_stride = 0;
static int frame_format = 8; // BGRx
static int frame_ready = 0;
static int pw_running = 0;

static void on_process(void *data)
{
	pw_buffer_internal *b;
	size_t copy_bytes;
	int w, h, stride;
	spa_data *d;

	(void)data;

	if (pw_stream == NULL || pw_lib.pw_stream_dequeue_buffer == NULL) { return; }
	b = (pw_buffer_internal*)pw_lib.pw_stream_dequeue_buffer(pw_stream);
	if (b == NULL || b->buffer == NULL || b->buffer->n_datas == 0 || b->buffer->datas == NULL)
	{
		if (b != NULL) { pw_lib.pw_stream_queue_buffer(pw_stream, (struct pw_buffer*)b); }
		return;
	}

	d = &(b->buffer->datas[0]);
	if (d->data == NULL)
	{
		pw_lib.pw_stream_queue_buffer(pw_stream, (struct pw_buffer*)b);
		return;
	}

	w = SCREEN_WIDTH > 0 ? SCREEN_WIDTH : frame_width;
	h = SCREEN_HEIGHT > 0 ? SCREEN_HEIGHT : frame_height;
	if (w <= 0 || h <= 0)
	{
		pw_lib.pw_stream_queue_buffer(pw_stream, (struct pw_buffer*)b);
		return;
	}
	stride = (d->chunk != NULL && d->chunk->stride > 0) ? d->chunk->stride : (w * 4);
	copy_bytes = (d->chunk != NULL && d->chunk->size > 0) ? d->chunk->size : (size_t)stride * (size_t)h;

	pthread_mutex_lock(&frame_mutex);
	if (latest_frame_capacity < copy_bytes)
	{
		void *tmp = realloc(latest_frame_data, copy_bytes);
		if (tmp == NULL)
		{
			pthread_mutex_unlock(&frame_mutex);
			pw_lib.pw_stream_queue_buffer(pw_stream, (struct pw_buffer*)b);
			return;
		}
		latest_frame_data = tmp;
		latest_frame_capacity = copy_bytes;
	}

	memcpy(latest_frame_data, d->data, copy_bytes);
	frame_width = w;
	frame_height = h;
	frame_stride = stride;
	frame_ready = 1;
	pthread_cond_signal(&frame_cond);
	pthread_mutex_unlock(&frame_mutex);

	pw_lib.pw_stream_queue_buffer(pw_stream, (struct pw_buffer*)b);
}

static void on_param_changed(void *data, uint32_t id, const void *param)
{
	(void)data;
	(void)id;
	(void)param;
	frame_format = 8;
}

static const struct pw_stream_events stream_events =
{
	.version = 3,
	.process = on_process,
	.param_changed = on_param_changed
};

int pw_client_init()
{
	char *override_path;
	const char *lib_name;

	if (pw_lib.lib != NULL) { return 1; }

	override_path = getenv("MESHAGENT_PIPEWIRE_LIB");
	lib_name = (override_path != NULL && override_path[0] != 0) ? override_path : "libpipewire-0.3.so.0";

	pw_lib.lib = dlopen(lib_name, RTLD_LAZY);
	if (pw_lib.lib == NULL)
	{
		if (logFile != NULL) { fprintf(logFile, "KVM Error: Failed to load %s (%s)\n", lib_name, dlerror()); }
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

	if (pw_lib.pw_init == NULL || pw_lib.pw_main_loop_new == NULL || pw_lib.pw_main_loop_destroy == NULL ||
		pw_lib.pw_main_loop_run == NULL || pw_lib.pw_main_loop_quit == NULL || pw_lib.pw_context_new == NULL ||
		pw_lib.pw_context_destroy == NULL || pw_lib.pw_context_connect == NULL || pw_lib.pw_stream_new_simple == NULL ||
		pw_lib.pw_stream_destroy == NULL || pw_lib.pw_stream_connect == NULL || pw_lib.pw_stream_dequeue_buffer == NULL ||
		pw_lib.pw_stream_queue_buffer == NULL)
	{
		pw_client_cleanup();
		return 0;
	}

	pw_lib.pw_init(NULL, NULL);
	pw_loop = pw_lib.pw_main_loop_new(NULL);
	if (pw_loop == NULL) { pw_client_cleanup(); return 0; }

	pw_ctx = pw_lib.pw_context_new(pw_loop, NULL, 0);
	if (pw_ctx == NULL) { pw_client_cleanup(); return 0; }

	pw_core = pw_lib.pw_context_connect(pw_ctx, NULL, 0);
	if (pw_core == NULL) { pw_client_cleanup(); return 0; }

	return 1;
}

void pw_client_cleanup()
{
	pthread_mutex_lock(&frame_mutex);
	pw_running = 0;
	pthread_cond_broadcast(&frame_cond);
	pthread_mutex_unlock(&frame_mutex);

	if (pw_loop != NULL && pw_lib.pw_main_loop_quit != NULL) { pw_lib.pw_main_loop_quit(pw_loop); }
	if (pw_stream != NULL && pw_lib.pw_stream_destroy != NULL) { pw_lib.pw_stream_destroy(pw_stream); }
	if (pw_ctx != NULL && pw_lib.pw_context_destroy != NULL) { pw_lib.pw_context_destroy(pw_ctx); }
	if (pw_loop != NULL && pw_lib.pw_main_loop_destroy != NULL) { pw_lib.pw_main_loop_destroy(pw_loop); }
	if (pw_lib.lib != NULL) { dlclose(pw_lib.lib); }

	pw_stream = NULL;
	pw_core = NULL;
	pw_ctx = NULL;
	pw_loop = NULL;
	pw_thread = 0;
	memset(&pw_lib, 0, sizeof(pw_lib));

	if (latest_frame_data != NULL) { free(latest_frame_data); }
	latest_frame_data = NULL;
	latest_frame_capacity = 0;
	frame_ready = 0;
}

int pw_client_start_streaming(uint32_t node_id)
{
	if (pw_core == NULL) { return 0; }
	pw_stream = pw_lib.pw_stream_new_simple(pw_loop, "MeshCentral KVM", NULL, &stream_events, NULL);
	if (pw_stream == NULL) { return 0; }

	if (pw_lib.pw_stream_connect(pw_stream, 0, node_id, (1 << 0) | (1 << 1), NULL, 0) != 0)
	{
		pw_lib.pw_stream_destroy(pw_stream);
		pw_stream = NULL;
		return 0;
	}

	pw_running = 1;
	if (pthread_create(&pw_thread, NULL, (void*(*)(void*))pw_lib.pw_main_loop_run, pw_loop) != 0)
	{
		pw_running = 0;
		pw_lib.pw_stream_destroy(pw_stream);
		pw_stream = NULL;
		return 0;
	}
	pthread_detach(pw_thread);
	return 1;
}

int pw_client_get_frame(void **data, int *width, int *height, int *stride, int *format)
{
	struct timespec ts;

	pthread_mutex_lock(&frame_mutex);
	while (pw_running && !frame_ready)
	{
		clock_gettime(CLOCK_REALTIME, &ts);
		ts.tv_sec += 2;
		if (pthread_cond_timedwait(&frame_cond, &frame_mutex, &ts) != 0) { break; }
	}

	if (!frame_ready)
	{
		pthread_mutex_unlock(&frame_mutex);
		return 0;
	}

	*data = latest_frame_data;
	*width = frame_width;
	*height = frame_height;
	*stride = frame_stride;
	*format = frame_format;
	frame_ready = 0;
	pthread_mutex_unlock(&frame_mutex);
	return 1;
}
