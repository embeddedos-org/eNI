// SPDX-License-Identifier: MIT
// Tests for the default names of the ROS 2 node (integrations/ros2)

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
    eni_ros2_config_t cfg;

    /* Names left out get the defaults, in the ROS 2 calls as well */
    memset(&cfg, 0, sizeof(cfg));
    assert(eni_ros2_init(&node, &cfg) == 0);
    assert(mock_ros2_name_count == 4);
    assert(strcmp(mock_ros2_names[0], "eni_bci_node") == 0);
    assert(strcmp(mock_ros2_names[1], "/eni/intent") == 0);
    assert(strcmp(mock_ros2_names[2], "/eni/signal") == 0);
    assert(strcmp(mock_ros2_names[3], "/eni/feedback") == 0);
    eni_ros2_shutdown(&node);

    /* Names that are set are used as they are */
    mock_ros2_name_count = 0;
    cfg.node_name = "my_node";
    cfg.signal_topic = "/my/signal";
    assert(eni_ros2_init(&node, &cfg) == 0);
    assert(strcmp(mock_ros2_names[0], "my_node") == 0);
    assert(strcmp(mock_ros2_names[1], "/eni/intent") == 0);
    assert(strcmp(mock_ros2_names[2], "/my/signal") == 0);
    eni_ros2_shutdown(&node);

    printf("[PASS] ros2 default names\n");
    return 0;
}
