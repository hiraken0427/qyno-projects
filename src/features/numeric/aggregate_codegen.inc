#include "aggregate_runtime.h"

static int aggregate_label;

static void gen_aggregate_builtin(Node *node)
{
    Type element = array_element(node->lhs->ty);
    int ready = rt_label("aggregate.ready");
    gen_expr(node->lhs);
    x64_mov_imm(R8, wide_tag(element));
    x64_mov_imm(R9, wide_tag(node->ty));
    x64_mov_imm(R10, node->val - BI_LIB_SUM);
    x64_call(aggregate_label);
    x64_test(R8, R8);
    x64_jcc(CC_Z, ready);
    int nonempty = rt_label("aggregate.nonempty");
    rt_cmp(R8, AGG_EMPTY);
    x64_jcc(CC_NZ, nonempty);
    gen_runtime_raise(node->tok, QMSG_0975, ERROR_RUNTIME_EMPTY_COLLECTION, EX_SOFTWARE);
    x64_bind(nonempty);
    int finite = rt_label("aggregate.finite");
    rt_cmp(R8, AGG_NONFINITE);
    x64_jcc(CC_NZ, finite);
    gen_runtime_raise(node->tok, QMSG_0976, ERROR_RUNTIME_NON_FINITE_VALUE, EX_SOFTWARE);
    x64_bind(finite);
    gen_runtime_raise(node->tok, QMSG_0977, ERROR_RUNTIME_ARITHMETIC_OVERFLOW, EX_SOFTWARE);
    x64_bind(ready);
}

static void gen_aggregate_runtime(void)
{
    int engine = rt_label("aggregate.engine");
    int done = rt_label("aggregate.done"), boxed = rt_label("aggregate.boxed");
    int frame = ((int)sizeof(AggregateRequest) + 15) & ~15;
#define AGG_OFFSET(field) (-frame + (int)offsetof(AggregateRequest, field))
    aggregate_label = rt_label("aggregate");
    gen_wide_request_runtime(engine, W_AGGREGATE);
    rt_enter(aggregate_label, frame / 8);
    x64_load(RCX, RAX, 24);
    x64_store(RBP, AGG_OFFSET(items), RCX);
    x64_load(RCX, RAX, 0);
    x64_store(RBP, AGG_OFFSET(length), RCX);
    x64_store(RBP, AGG_OFFSET(from), R8);
    x64_store(RBP, AGG_OFFSET(to), R9);
    x64_store(RBP, AGG_OFFSET(operation), R10);
    x64_lea(RDI, RBP, -frame);
    x64_call(engine);
    x64_load(R8, RBP, AGG_OFFSET(status));
    x64_load(RAX, RBP, AGG_OFFSET(result));
    x64_test(R8, R8);
    x64_jcc(CC_NZ, done);
    x64_load(R9, RBP, AGG_OFFSET(to));
    rt_cmp(R9, -128);
    x64_jcc(CC_Z, boxed);
    rt_cmp(R9, 128);
    x64_jcc(CC_Z, boxed);
    rt_cmp(R9, W_QUAD);
    x64_jcc(CC_NZ, done);
    x64_bind(boxed);
    x64_mov_imm(RDI, 16);
    x64_call(alloc_label);
    x64_load(RCX, RBP, AGG_OFFSET(result));
    x64_store(RAX, 0, RCX);
    x64_load(RCX, RBP, AGG_OFFSET(result) + 8);
    x64_store(RAX, 8, RCX);
    x64_bind(done);
    rt_leave();
#undef AGG_OFFSET
}
