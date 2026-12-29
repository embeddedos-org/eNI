// SPDX-License-Identifier: MIT
// Tests for the intent message of the ROS 2 node (integrations/ros2)

#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "eni/json.h"

/* The node has no public header, and its ROS 2 code is compiled only with
 * ENI_HAS_ROS2: include the source, with the stand-in for rclc from mocks/ros2. */
#define ENI_HAS_ROS2
#include "../integrations/ros2/src/eni_ros2_node.c"

static eni_ros2_node_t node;

/* Publish an intent and read its name back out of the JSON message */
static void check_name(const char *name)
{
    eni_json_value_t msg;
    assert(eni_ros2_publish_intent(&node, name, 0.5f, 3) == 0);
    assert(eni_json_parse(mock_ros2_published, &msg) == ENI_OK);
    const char *got = eni_json_get_string(&msg, "intent", NULL);
    assert(got && strcmp(got, name) == 0);
    assert((int)eni_json_get_number(&msg, "class_id", -1) == 3);
    eni_json_free(&msg);
}

int main(void)
{
    eni_ros2_config_t cfg = {"node", "/intent", "/signal", "/feedback", 30};
    assert(eni_ros2_init(&node, &cfg) == 0);

    check_name("motor_intent");
    check_name("say \"yes\"");
    check_name("left\\right");
    check_name("two\nlines");

    /* A name that does not fit is refused, not published as cut-off JSON */
    char longest[600];
    memset(longest, 'a', sizeof(longest) - 1);
    longest[sizeof(longest) - 1] = '\0';
    mock_ros2_published[0] = '\0';
    assert(eni_ros2_publish_intent(&node, longest, 0.5f, 3) == -1);
    assert(mock_ros2_published[0] == '\0');

    eni_ros2_shutdown(&node);
    printf("[PASS] ros2 intent message\n");
    return 0;
}
