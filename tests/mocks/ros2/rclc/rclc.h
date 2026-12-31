// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// Stand-in for the parts of rclc, rcl and std_msgs that eni_ros2_node.c uses,
// so that its ENI_HAS_ROS2 code can be tested without ROS 2. Like rcl, it
// refuses a NULL name with RCL_RET_INVALID_ARGUMENT. It records the names the
// node was created with and the last string it published.

#ifndef ENI_MOCK_RCLC_H
#define ENI_MOCK_RCLC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef int rcl_ret_t;
#define RCL_RET_OK 0
#define RCL_RET_INVALID_ARGUMENT 11
#define RCL_MS_TO_NS(ms) ((int64_t)(ms) * 1000000)

typedef struct { int unused; } rcl_allocator_t;
typedef struct { int unused; } rcl_init_options_t;
typedef struct { int unused; } rcl_context_t;
typedef struct { rcl_context_t context; } rclc_support_t;
typedef struct { int unused; } rcl_node_t;
typedef struct { int unused; } rcl_publisher_t;
typedef struct { int unused; } rcl_subscription_t;
typedef struct { int unused; } rclc_executor_t;
typedef enum { ON_NEW_DATA, ALWAYS } rclc_executor_handle_invocation_t;

typedef struct { char *data; size_t size, capacity; } rosidl_runtime_c__String;
typedef struct { float *data; size_t size, capacity; } rosidl_runtime_c__float__Sequence;
typedef struct { rosidl_runtime_c__String data; } std_msgs__msg__String;
typedef struct { rosidl_runtime_c__float__Sequence data; } std_msgs__msg__Float32MultiArray;
#define ROSIDL_GET_MSG_TYPE_SUPPORT(pkg, sub, name) (#pkg "/" #sub "/" #name)

static char mock_ros2_names[4][64]; /* node, publishers, subscription, in order */
static int  mock_ros2_name_count;
static char mock_ros2_published[1024];
/* rclc takes an rcl_allocator_t * here; void * so that a test can check it */
static void *mock_ros2_support_arg;

static inline rcl_ret_t mock_ros2_name(const char *name)
{
    if (!name) return RCL_RET_INVALID_ARGUMENT;
    if (mock_ros2_name_count < 4)
        snprintf(mock_ros2_names[mock_ros2_name_count++], sizeof(mock_ros2_names[0]), "%s", name);
    return RCL_RET_OK;
}

static inline rcl_allocator_t rcl_get_default_allocator(void) { rcl_allocator_t a = {0}; return a; }
static inline rcl_init_options_t rcl_get_zero_initialized_init_options(void) { rcl_init_options_t o = {0}; return o; }
static inline rcl_ret_t rcl_init_options_init(rcl_init_options_t *o, rcl_allocator_t a) { (void)o; (void)a; return RCL_RET_OK; }
static inline rcl_ret_t rclc_support_init(rclc_support_t *s, int argc, char const *const *argv, void *allocator) { (void)s; (void)argc; (void)argv; mock_ros2_support_arg = allocator; return RCL_RET_OK; }
static inline rcl_ret_t rclc_support_fini(rclc_support_t *s) { (void)s; return RCL_RET_OK; }
static inline rcl_ret_t rclc_node_init_default(rcl_node_t *n, const char *name, const char *ns, rclc_support_t *s) { (void)n; (void)ns; (void)s; return mock_ros2_name(name); }
static inline rcl_ret_t rcl_node_fini(rcl_node_t *n) { (void)n; return RCL_RET_OK; }
static inline rcl_ret_t rclc_publisher_init_default(rcl_publisher_t *p, const rcl_node_t *n, const char *type, const char *topic) { (void)p; (void)n; (void)type; return mock_ros2_name(topic); }
static inline rcl_ret_t rcl_publisher_fini(rcl_publisher_t *p, rcl_node_t *n) { (void)p; (void)n; return RCL_RET_OK; }
static inline rcl_ret_t rclc_subscription_init_default(rcl_subscription_t *s, rcl_node_t *n, const char *type, const char *topic) { (void)s; (void)n; (void)type; return mock_ros2_name(topic); }
static inline rcl_ret_t rcl_subscription_fini(rcl_subscription_t *s, rcl_node_t *n) { (void)s; (void)n; return RCL_RET_OK; }

static inline rcl_ret_t rclc_executor_init(rclc_executor_t *e, rcl_context_t *c, size_t handles, const rcl_allocator_t *a) { (void)e; (void)c; (void)handles; (void)a; return RCL_RET_OK; }
static inline rcl_ret_t rclc_executor_add_subscription(rclc_executor_t *e, rcl_subscription_t *s, void *msg, void (*cb)(const void *), rclc_executor_handle_invocation_t inv) { (void)e; (void)s; (void)msg; (void)cb; (void)inv; return RCL_RET_OK; }
static inline rcl_ret_t rclc_executor_spin_some(rclc_executor_t *e, uint64_t timeout_ns) { (void)e; (void)timeout_ns; return RCL_RET_OK; }
static inline rcl_ret_t rclc_executor_fini(rclc_executor_t *e) { (void)e; return RCL_RET_OK; }

static inline bool std_msgs__msg__String__init(std_msgs__msg__String *m) { memset(m, 0, sizeof(*m)); return true; }
static inline void std_msgs__msg__String__fini(std_msgs__msg__String *m) { free(m->data.data); memset(m, 0, sizeof(*m)); }
static inline bool std_msgs__msg__Float32MultiArray__init(std_msgs__msg__Float32MultiArray *m) { memset(m, 0, sizeof(*m)); return true; }
static inline void std_msgs__msg__Float32MultiArray__fini(std_msgs__msg__Float32MultiArray *m) { free(m->data.data); memset(m, 0, sizeof(*m)); }

static inline bool rosidl_runtime_c__String__assign(rosidl_runtime_c__String *s, const char *value)
{
    size_t len = strlen(value);
    char *copy = (char *)malloc(len + 1);
    if (!copy) return false;
    memcpy(copy, value, len + 1);
    free(s->data);
    s->data = copy;
    s->size = len;
    s->capacity = len + 1;
    snprintf(mock_ros2_published, sizeof(mock_ros2_published), "%s", value);
    return true;
}

static inline bool rosidl_runtime_c__float__Sequence__init(rosidl_runtime_c__float__Sequence *s, size_t size)
{
    s->data = (float *)calloc(size ? size : 1, sizeof(float));
    s->size = s->capacity = s->data ? size : 0;
    return s->data != NULL;
}

static inline rcl_ret_t rcl_publish(const rcl_publisher_t *p, const void *msg, void *allocation) { (void)p; (void)msg; (void)allocation; return RCL_RET_OK; }

#endif /* ENI_MOCK_RCLC_H */
