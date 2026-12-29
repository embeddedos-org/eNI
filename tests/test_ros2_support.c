// SPDX-License-Identifier: MIT
// Tests for the rclc support setup of the ROS 2 node (integrations/ros2)

#include <assert.h>
#include <stdio.h>
#include <string.h>

/* The node has no public header, and its ROS 2 code is compiled only with
 * ENI_HAS_ROS2: include the source, with the stand-in for rclc from mocks/ros2. */
#define ENI_HAS_ROS2
#include "../integrations/ros2/src/eni_ros2_node.c"

int main(void)
{
    static eni_ros2_node_t node;
    eni_ros2_config_t cfg = {"node", "/intent", "/signal", "/feedback", 30};

    /* rclc keeps the allocator it is given, so it must be the node's own */
    assert(eni_ros2_init(&node, &cfg) == 0);
    assert(mock_ros2_support_arg == &node.allocator);
    eni_ros2_shutdown(&node);

    printf("[PASS] ros2 support\n");
    return 0;
}
