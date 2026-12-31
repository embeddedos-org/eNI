// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * Tests for the minimal ONNX protobuf parser (common/nn/src/onnx_loader.c)
 * through its public API: model, graph, node and initializer fields,
 * op-type mapping, skipping of fields the parser does not read, limits,
 * validation, accessors and loading from a file.
 *
 * Models are written byte by byte in protobuf wire format: a key is the
 * varint (field << 3) | wire_type; a length-delimited field (wire type 2)
 * is followed by a varint length and that many bytes.
 *
 * Not covered here, because open fix PRs change them:
 *  - a length that runs past the end of its buffer, or a skipped field that
 *    does (PRs #170, #172, #374);
 *  - initializer data that does not fit in raw_data, and more initializers
 *    than the tensor table holds (PRs #174, #372);
 *  - eni_onnx_config_t.max_layers (PR #176): every config below sets it to
 *    ENI_ONNX_MAX_LAYERS, and the layer-count limit is only checked with a
 *    NULL config;
 *  - node attributes, graph name, int32/int64 data, the opset domain,
 *    packed dims and weight/bias links (PRs #362, #364, #366, #368, #370,
 *    #376): the models below use none of those fields, and the tests do
 *    not read kernel_size/stride/padding, name, weight_idx or bias_idx.
 */
#include <stdio.h>
#include <string.h>
#include "eni/onnx_loader.h"

static int passed = 0;
static int failed = 0;

#define ASSERT(cond)                                                    \
    do {                                                                \
        if (!(cond)) {                                                  \
            printf("  [FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond);  \
            failed++;                                                   \
            return;                                                     \
        }                                                               \
    } while (0)
#define PASS(name) do { printf("[PASS] %s\n", name); passed++; } while (0)

/* ---- protobuf writer ----------------------------------------------------- */

typedef struct {
    uint8_t  d[4096];
    uint32_t n;
} pb_buf_t;

static void pb_varint(pb_buf_t *b, uint64_t v)
{
    do {
        uint8_t byte = (uint8_t)(v & 0x7F);
        v >>= 7;
        if (v) byte |= 0x80;
        b->d[b->n++] = byte;
    } while (v);
}

static void pb_key(pb_buf_t *b, uint32_t field, uint32_t wire)
{
    pb_varint(b, ((uint64_t)field << 3) | wire);
}

static void pb_uint(pb_buf_t *b, uint32_t field, uint64_t v)
{
    pb_key(b, field, 0);
    pb_varint(b, v);
}

static void pb_bytes(pb_buf_t *b, uint32_t field, const void *data, uint32_t len)
{
    pb_key(b, field, 2);
    pb_varint(b, len);
    memcpy(b->d + b->n, data, len);
    b->n += len;
}

static void pb_str(pb_buf_t *b, uint32_t field, const char *s)
{
    pb_bytes(b, field, s, (uint32_t)strlen(s));
}

static void pb_msg(pb_buf_t *b, uint32_t field, const pb_buf_t *sub)
{
    pb_bytes(b, field, sub->d, sub->n);
}

static void pb_fixed64(pb_buf_t *b, uint32_t field)
{
    pb_key(b, field, 1);
    for (int i = 0; i < 8; i++) b->d[b->n++] = (uint8_t)(0xA0 + i);
}

static void pb_fixed32(pb_buf_t *b, uint32_t field)
{
    pb_key(b, field, 5);
    for (int i = 0; i < 4; i++) b->d[b->n++] = (uint8_t)(0xB0 + i);
}

/* NodeProto: input 1, output 2, name 3, op_type 4. */
static void add_node(pb_buf_t *graph, const char *name, const char *op,
                     int inputs, int outputs)
{
    pb_buf_t node = { {0}, 0 };
    for (int i = 0; i < inputs; i++) pb_str(&node, 1, "in");
    for (int i = 0; i < outputs; i++) pb_str(&node, 2, "out");
    pb_str(&node, 3, name);
    pb_str(&node, 4, op);
    pb_msg(graph, 1, &node);
}

/* ModelProto with ir_version 1 and the graph as field 7. */
static void wrap_graph(pb_buf_t *model, const pb_buf_t *graph)
{
    model->n = 0;
    pb_uint(model, 1, 8);
    pb_msg(model, 7, graph);
}

/* ---- fixtures ------------------------------------------------------------ */

/* The model holds an 8 KiB raw-data table: keep it static. */
static eni_onnx_model_t model;
static eni_onnx_model_t zeroed; /* never loaded */
static pb_buf_t g, m;
static const eni_onnx_config_t cfg_default = {
    ENI_ONNX_MAX_MODEL_SIZE, ENI_ONNX_MAX_LAYERS
};
static uint8_t big[ENI_ONNX_MAX_MODEL_SIZE + 1]; /* all zero */

static const float w_data[6] = { 1, 2, 3, 4, 5, 6 };
static const float b_data[2] = { -1, -2 };

/* ir_version 7, opset 13, Conv(x, w, b) -> y then Relu(y) -> z, with w
 * [2, 3] and b [2] as float initializers in raw_data. */
static void build_small_model(void)
{
    pb_buf_t node = { {0}, 0 }, t = { {0}, 0 }, opset = { {0}, 0 };

    g.n = 0;
    pb_str(&node, 1, "x");
    pb_str(&node, 1, "w");
    pb_str(&node, 1, "b");
    pb_str(&node, 2, "y");
    pb_str(&node, 3, "conv0");
    pb_str(&node, 4, "Conv");
    pb_msg(&g, 1, &node);

    node.n = 0;
    pb_str(&node, 1, "y");
    pb_str(&node, 2, "z");
    pb_str(&node, 3, "relu0");
    pb_str(&node, 4, "Relu");
    pb_msg(&g, 1, &node);

    /* TensorProto: dims 1, data_type 2, name 8, raw_data 9 */
    pb_uint(&t, 1, 2);
    pb_uint(&t, 1, 3);
    pb_uint(&t, 2, ENI_ONNX_DTYPE_FLOAT32);
    pb_str(&t, 8, "w");
    pb_bytes(&t, 9, w_data, sizeof(w_data));
    pb_msg(&g, 5, &t);

    t.n = 0;
    pb_uint(&t, 1, 2);
    pb_uint(&t, 2, ENI_ONNX_DTYPE_FLOAT32);
    pb_str(&t, 8, "b");
    pb_bytes(&t, 9, b_data, sizeof(b_data));
    pb_msg(&g, 5, &t);

    m.n = 0;
    pb_uint(&m, 1, 7);
    pb_uint(&opset, 2, 13);
    pb_msg(&m, 8, &opset);
    pb_msg(&m, 7, &g);
}

static void check_small_model(int *ok)
{
    *ok = 0;
    ASSERT(model.valid);
    ASSERT(model.ir_version == 7);
    ASSERT(model.opset_version == 13);
    ASSERT(model.num_layers == 2);
    ASSERT(strcmp(model.layers[0].name, "conv0") == 0);
    ASSERT(model.layers[0].op_type == ENI_ONNX_OP_CONV);
    ASSERT(model.layers[0].input_count == 3);
    ASSERT(model.layers[0].output_count == 1);
    ASSERT(strcmp(model.layers[1].name, "relu0") == 0);
    ASSERT(model.layers[1].op_type == ENI_ONNX_OP_RELU);
    ASSERT(model.layers[1].input_count == 1);
    ASSERT(model.layers[1].output_count == 1);

    ASSERT(model.num_tensors == 2);
    const eni_onnx_tensor_t *w = &model.tensors[0], *b = &model.tensors[1];
    ASSERT(strcmp(w->name, "w") == 0);
    ASSERT(w->dtype == ENI_ONNX_DTYPE_FLOAT32);
    ASSERT(w->num_dims == 2 && w->dims[0] == 2 && w->dims[1] == 3);
    ASSERT(w->data_offset == 0 && w->data_size == sizeof(w_data));
    ASSERT(strcmp(b->name, "b") == 0);
    ASSERT(b->num_dims == 1 && b->dims[0] == 2);
    ASSERT(b->data_offset == sizeof(w_data) && b->data_size == sizeof(b_data));
    ASSERT(model.raw_data_used == sizeof(w_data) + sizeof(b_data));
    ASSERT(memcmp(model.raw_data, w_data, sizeof(w_data)) == 0);
    ASSERT(memcmp(model.raw_data + sizeof(w_data), b_data, sizeof(b_data)) == 0);
    *ok = 1;
}

/* ---- tests --------------------------------------------------------------- */

static void test_null_arguments(void)
{
    uint8_t one = 0;

    ASSERT(eni_onnx_load_from_buffer(NULL, &one, 1, NULL) == ENI_ONNX_ERR_NULL);
    ASSERT(eni_onnx_load_from_buffer(&model, NULL, 1, NULL) == ENI_ONNX_ERR_NULL);
    ASSERT(eni_onnx_load_from_file(NULL, "x.onnx", NULL) == ENI_ONNX_ERR_NULL);
    ASSERT(eni_onnx_load_from_file(&model, NULL, NULL) == ENI_ONNX_ERR_NULL);
    ASSERT(eni_onnx_validate(NULL) == ENI_ONNX_ERR_NULL);
    ASSERT(eni_onnx_get_layer_count(NULL) == 0);
    ASSERT(eni_onnx_get_layer(NULL, 0) == NULL);
    PASS("null_arguments");
}

static void test_small_model(void)
{
    int ok;

    build_small_model();
    ASSERT(eni_onnx_load_from_buffer(&model, m.d, m.n, NULL) == ENI_ONNX_OK);
    check_small_model(&ok);
    ASSERT(ok);
    ASSERT(eni_onnx_validate(&model) == ENI_ONNX_OK);
    ASSERT(eni_onnx_get_layer_count(&model) == 2);
    ASSERT(eni_onnx_get_layer(&model, 0) == &model.layers[0]);
    ASSERT(eni_onnx_get_layer(&model, 1) == &model.layers[1]);
    ASSERT(eni_onnx_get_layer(&model, 2) == NULL);
    ASSERT(eni_onnx_get_layer(&model, UINT32_MAX) == NULL);

    /* same result with an explicit config */
    ASSERT(eni_onnx_load_from_buffer(&model, m.d, m.n, &cfg_default) == ENI_ONNX_OK);
    check_small_model(&ok);
    ASSERT(ok);
    PASS("small_model");
}

static void test_op_type_mapping(void)
{
    static const struct { const char *name; eni_onnx_op_t op; } ops[] = {
        { "Conv", ENI_ONNX_OP_CONV },         { "Relu", ENI_ONNX_OP_RELU },
        { "Sigmoid", ENI_ONNX_OP_SIGMOID },   { "Tanh", ENI_ONNX_OP_TANH },
        { "MatMul", ENI_ONNX_OP_MATMUL },     { "Add", ENI_ONNX_OP_ADD },
        { "LSTM", ENI_ONNX_OP_LSTM },         { "Softmax", ENI_ONNX_OP_SOFTMAX },
        { "Flatten", ENI_ONNX_OP_FLATTEN },   { "MaxPool", ENI_ONNX_OP_MAXPOOL },
        { "AveragePool", ENI_ONNX_OP_AVGPOOL },
        { "BatchNormalization", ENI_ONNX_OP_BATCHNORM },
        { "Gemm", ENI_ONNX_OP_GEMM },
    };
    const uint32_t n = sizeof(ops) / sizeof(ops[0]);

    g.n = 0;
    for (uint32_t i = 0; i < n; i++) add_node(&g, ops[i].name, ops[i].name, 1, 1);
    wrap_graph(&m, &g);
    ASSERT(eni_onnx_load_from_buffer(&model, m.d, m.n, NULL) == ENI_ONNX_OK);
    ASSERT(model.num_layers == n);
    for (uint32_t i = 0; i < n; i++) ASSERT(model.layers[i].op_type == ops[i].op);
    ASSERT(eni_onnx_validate(&model) == ENI_ONNX_OK);

    /* names are matched exactly */
    const char *unknown[] = { "conv", "Conv2D", "Re", "", "Foo" };
    for (uint32_t i = 0; i < 5; i++) {
        g.n = 0;
        add_node(&g, "a", "Relu", 1, 1);
        add_node(&g, "b", unknown[i], 1, 1);
        wrap_graph(&m, &g);
        ASSERT(eni_onnx_load_from_buffer(&model, m.d, m.n, NULL) == ENI_ONNX_OK);
        ASSERT(model.num_layers == 2);
        ASSERT(model.layers[1].op_type == ENI_ONNX_OP_UNKNOWN);
        ASSERT(eni_onnx_validate(&model) == ENI_ONNX_ERR_UNSUPPORTED_OP);
    }

    /* a node without op_type is unknown too */
    g.n = 0;
    pb_buf_t node = { {0}, 0 };
    pb_str(&node, 3, "bare");
    pb_msg(&g, 1, &node);
    wrap_graph(&m, &g);
    ASSERT(eni_onnx_load_from_buffer(&model, m.d, m.n, NULL) == ENI_ONNX_OK);
    ASSERT(model.layers[0].op_type == ENI_ONNX_OP_UNKNOWN);
    ASSERT(model.layers[0].input_count == 0 && model.layers[0].output_count == 0);
    ASSERT(eni_onnx_validate(&model) == ENI_ONNX_ERR_UNSUPPORTED_OP);
    PASS("op_type_mapping");
}

/* Names longer than ENI_ONNX_MAX_NAME_LEN - 1 keep their first 63 bytes. */
static void test_long_names_truncated(void)
{
    char longname[100];
    memset(longname, 'n', 70);
    longname[70] = '\0';
    char longop[100];
    strcpy(longop, "Relu");
    memset(longop + 4, 'x', 70);
    longop[74] = '\0';

    pb_buf_t t = { {0}, 0 };
    g.n = 0;
    add_node(&g, longname, "Relu", 1, 1);
    add_node(&g, "x", longop, 1, 1);
    pb_str(&t, 8, longname);
    pb_msg(&g, 5, &t);
    wrap_graph(&m, &g);
    ASSERT(eni_onnx_load_from_buffer(&model, m.d, m.n, NULL) == ENI_ONNX_OK);
    ASSERT(strlen(model.layers[0].name) == ENI_ONNX_MAX_NAME_LEN - 1);
    ASSERT(strncmp(model.layers[0].name, longname, ENI_ONNX_MAX_NAME_LEN - 1) == 0);
    ASSERT(strlen(model.tensors[0].name) == ENI_ONNX_MAX_NAME_LEN - 1);
    /* the op name is cut to 63 bytes before lookup, so it is not "Relu" */
    ASSERT(model.layers[1].op_type == ENI_ONNX_OP_UNKNOWN);

    /* exactly 63 bytes fit whole */
    longname[ENI_ONNX_MAX_NAME_LEN - 1] = '\0';
    g.n = 0;
    add_node(&g, longname, "Relu", 1, 1);
    wrap_graph(&m, &g);
    ASSERT(eni_onnx_load_from_buffer(&model, m.d, m.n, NULL) == ENI_ONNX_OK);
    ASSERT(strcmp(model.layers[0].name, longname) == 0);
    PASS("long_names_truncated");
}

/* Fields the parser does not read, of every wire type, are skipped at the
 * model, graph, node and tensor level without disturbing the rest. */
static void test_unknown_fields_skipped(void)
{
    pb_buf_t node = { {0}, 0 }, t = { {0}, 0 }, opset = { {0}, 0 };
    const uint8_t blob[3] = { 0xFF, 0xFF, 0xFF };

    g.n = 0;
    pb_fixed64(&g, 20);
    pb_bytes(&g, 11, blob, sizeof(blob));         /* graph input */
    pb_uint(&node, 30, 300);
    pb_str(&node, 6, "doc");                      /* doc_string */
    pb_str(&node, 3, "n0");
    pb_fixed32(&node, 31);
    pb_str(&node, 7, "ai.onnx");                  /* domain */
    pb_str(&node, 4, "Tanh");
    pb_fixed64(&node, 32);
    pb_msg(&g, 1, &node);
    pb_uint(&g, 21, 123456789);
    pb_fixed32(&t, 20);
    pb_uint(&t, 1, 4);
    pb_str(&t, 12, "tensor doc");                 /* doc_string */
    pb_fixed64(&t, 21);
    pb_uint(&t, 2, ENI_ONNX_DTYPE_INT8);
    pb_str(&t, 8, "t0");
    pb_bytes(&t, 9, blob, sizeof(blob));
    pb_msg(&g, 5, &t);
    pb_fixed32(&g, 22);

    m.n = 0;
    pb_str(&m, 2, "producer");                    /* producer_name */
    pb_fixed64(&m, 20);
    pb_uint(&m, 1, 9);
    pb_uint(&m, 5, 42);                           /* model_version */
    pb_fixed32(&m, 21);
    pb_uint(&opset, 30, 7);
    pb_fixed64(&opset, 31);
    pb_uint(&opset, 2, 17);
    pb_fixed32(&opset, 32);
    pb_msg(&m, 8, &opset);
    pb_msg(&m, 7, &g);
    pb_str(&m, 6, "doc");                         /* doc_string */

    ASSERT(eni_onnx_load_from_buffer(&model, m.d, m.n, NULL) == ENI_ONNX_OK);
    ASSERT(model.ir_version == 9);
    ASSERT(model.opset_version == 17);
    ASSERT(model.num_layers == 1);
    ASSERT(strcmp(model.layers[0].name, "n0") == 0);
    ASSERT(model.layers[0].op_type == ENI_ONNX_OP_TANH);
    ASSERT(model.num_tensors == 1);
    ASSERT(strcmp(model.tensors[0].name, "t0") == 0);
    ASSERT(model.tensors[0].dtype == ENI_ONNX_DTYPE_INT8);
    ASSERT(model.tensors[0].num_dims == 1 && model.tensors[0].dims[0] == 4);
    ASSERT(model.tensors[0].data_size == 3);
    ASSERT(model.raw_data[0] == 0xFF && model.raw_data_used == 3);
    PASS("unknown_fields_skipped");
}

/* At most ENI_ONNX_MAX_DIMS dims are kept; later ones are skipped. A
 * tensor without data has data_size 0. */
static void test_tensor_dims_limit(void)
{
    pb_buf_t t = { {0}, 0 };

    g.n = 0;
    for (uint32_t d = 1; d <= ENI_ONNX_MAX_DIMS + 2; d++) pb_uint(&t, 1, d * 10);
    pb_str(&t, 8, "many");
    pb_msg(&g, 5, &t);
    wrap_graph(&m, &g);
    ASSERT(eni_onnx_load_from_buffer(&model, m.d, m.n, NULL) == ENI_ONNX_OK);
    ASSERT(model.num_tensors == 1);
    ASSERT(model.tensors[0].num_dims == ENI_ONNX_MAX_DIMS);
    for (uint32_t d = 0; d < ENI_ONNX_MAX_DIMS; d++) {
        ASSERT(model.tensors[0].dims[d] == (d + 1) * 10);
    }
    ASSERT(strcmp(model.tensors[0].name, "many") == 0);
    ASSERT(model.tensors[0].data_size == 0);
    ASSERT(model.raw_data_used == 0);
    PASS("tensor_dims_limit");
}

/* ENI_ONNX_MAX_LAYERS nodes load; one more is refused (NULL config). */
static void test_layer_table_limit(void)
{
    g.n = 0;
    for (uint32_t i = 0; i < ENI_ONNX_MAX_LAYERS; i++) add_node(&g, "r", "Relu", 1, 1);
    wrap_graph(&m, &g);
    ASSERT(eni_onnx_load_from_buffer(&model, m.d, m.n, NULL) == ENI_ONNX_OK);
    ASSERT(eni_onnx_get_layer_count(&model) == ENI_ONNX_MAX_LAYERS);
    ASSERT(eni_onnx_get_layer(&model, ENI_ONNX_MAX_LAYERS - 1) != NULL);

    add_node(&g, "r", "Relu", 1, 1);
    wrap_graph(&m, &g);
    ASSERT(eni_onnx_load_from_buffer(&model, m.d, m.n, NULL) == ENI_ONNX_ERR_LAYER_COUNT);
    ASSERT(!model.valid);
    ASSERT(eni_onnx_get_layer_count(&model) == 0);
    ASSERT(eni_onnx_validate(&model) == ENI_ONNX_ERR_FORMAT);
    PASS("layer_table_limit");
}

/* size > max_model_size is refused before parsing; equal is accepted. */
static void test_model_size_limit(void)
{
    const eni_onnx_config_t small = { 10, ENI_ONNX_MAX_LAYERS };

    /* all-zero bytes are field-0 varints, skipped */
    ASSERT(eni_onnx_load_from_buffer(&model, big, ENI_ONNX_MAX_MODEL_SIZE, NULL) == ENI_ONNX_OK);
    ASSERT(model.valid && model.num_layers == 0);
    ASSERT(eni_onnx_load_from_buffer(&model, big, ENI_ONNX_MAX_MODEL_SIZE + 1, NULL) ==
           ENI_ONNX_ERR_SIZE);

    ASSERT(eni_onnx_load_from_buffer(&model, big, 10, &small) == ENI_ONNX_OK);
    ASSERT(eni_onnx_load_from_buffer(&model, big, 11, &small) == ENI_ONNX_ERR_SIZE);
    PASS("model_size_limit");
}

/* An empty buffer parses to a valid model with no layers, which
 * validate() refuses. */
static void test_empty_model_and_validate(void)
{
    uint8_t none = 0;

    ASSERT(eni_onnx_load_from_buffer(&model, &none, 0, NULL) == ENI_ONNX_OK);
    ASSERT(model.valid);
    ASSERT(model.num_layers == 0 && model.num_tensors == 0);
    ASSERT(eni_onnx_validate(&model) == ENI_ONNX_ERR_FORMAT);
    ASSERT(eni_onnx_get_layer(&model, 0) == NULL);

    /* never loaded */
    ASSERT(eni_onnx_validate(&zeroed) == ENI_ONNX_ERR_FORMAT);
    ASSERT(eni_onnx_get_layer_count(&zeroed) == 0);
    ASSERT(eni_onnx_get_layer(&zeroed, 0) == NULL);
    PASS("empty_model_and_validate");
}

/* Loading a second model replaces everything from the first. */
static void test_reload_clears_previous(void)
{
    uint8_t none = 0;

    build_small_model();
    ASSERT(eni_onnx_load_from_buffer(&model, m.d, m.n, NULL) == ENI_ONNX_OK);
    ASSERT(eni_onnx_load_from_buffer(&model, &none, 0, NULL) == ENI_ONNX_OK);
    ASSERT(model.ir_version == 0 && model.opset_version == 0);
    ASSERT(model.num_layers == 0 && model.num_tensors == 0);
    ASSERT(model.raw_data_used == 0 && model.raw_data[0] == 0);
    ASSERT(model.layers[0].name[0] == '\0');
    PASS("reload_clears_previous");
}

static int write_file(const char *path, const void *data, size_t len)
{
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    size_t w = len ? fwrite(data, 1, len, f) : 0;
    fclose(f);
    return w == len ? 0 : -1;
}

/* Files go in the working directory (the build tree under ctest). */
static void test_load_from_file(void)
{
    const char *path = "test_onnx_loader_api.tmp.onnx";
    const eni_onnx_config_t small = { 10, ENI_ONNX_MAX_LAYERS };
    int ok;

    remove(path);
    ASSERT(eni_onnx_load_from_file(&model, path, NULL) == ENI_ONNX_ERR_IO);

    build_small_model();
    ASSERT(write_file(path, m.d, m.n) == 0);
    ASSERT(eni_onnx_load_from_file(&model, path, NULL) == ENI_ONNX_OK);
    check_small_model(&ok);
    ASSERT(ok);
    ASSERT(eni_onnx_validate(&model) == ENI_ONNX_OK);
    /* the config reaches the buffer loader */
    ASSERT(eni_onnx_load_from_file(&model, path, &small) == ENI_ONNX_ERR_SIZE);

    ASSERT(write_file(path, NULL, 0) == 0);
    ASSERT(eni_onnx_load_from_file(&model, path, NULL) == ENI_ONNX_ERR_SIZE);

    ASSERT(write_file(path, big, ENI_ONNX_MAX_MODEL_SIZE) == 0);
    ASSERT(eni_onnx_load_from_file(&model, path, NULL) == ENI_ONNX_OK);
    ASSERT(write_file(path, big, ENI_ONNX_MAX_MODEL_SIZE + 1) == 0);
    ASSERT(eni_onnx_load_from_file(&model, path, NULL) == ENI_ONNX_ERR_SIZE);

    ASSERT(remove(path) == 0);
    PASS("load_from_file");
}

int main(void)
{
    printf("=== ONNX loader API tests ===\n");
    test_null_arguments();
    test_small_model();
    test_op_type_mapping();
    test_long_names_truncated();
    test_unknown_fields_skipped();
    test_tensor_dims_limit();
    test_layer_table_limit();
    test_model_size_limit();
    test_empty_model_and_validate();
    test_reload_clears_previous();
    test_load_from_file();
    printf("=== %d passed, %d failed ===\n", passed, failed);
    return failed ? 1 : 0;
}
