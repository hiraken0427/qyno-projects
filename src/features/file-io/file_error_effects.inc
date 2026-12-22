/* Error sets for file-close checking. Keep this independent of ownership:
 * a pure computation can transfer control to a caller's case or finally. */
static FcErrors fc_gui_errors(Node *n)
{
    FcErrors text = FC_RUNTIME_CODE(ERROR_RUNTIME_DLL_INVALID_STRING) |
                    FC_RUNTIME_CODE(ERROR_RUNTIME_DLL_ENCODING);
    if (n->val>=1024 || (n->val>BI_GUI_OPEN && n->val<BI_FILE_OPEN)) return FC_ALL_ERRORS;
    if (n->val == GUI_LOAD_IMAGE)
        return (n->embedded ? FC_IO_INVALID_DATA | (FC_BIT(ERROR_IO_OUT_OF_RANGE)) : FC_IO_ERROR_CODES) |
               FC_RUNTIME_CODE(ERROR_WINDOW_OPERATION) |
               FC_RUNTIME_CODE(ERROR_RUNTIME_DLL_LOAD) | FC_RUNTIME_CODE(ERROR_RUNTIME_DLL_SYMBOL);
    if (n->val == GUI_OPEN)
        return text | FC_RUNTIME_CODE(ERROR_WINDOW_OPERATION) |
               FC_RUNTIME_CODE(ERROR_WINDOW_SIZE) | FC_RUNTIME_CODE(ERROR_WINDOW_ACTIVE) |
               FC_RUNTIME_CODE(ERROR_WINDOW_CREATE) | FC_RUNTIME_CODE(ERROR_RUNTIME_DLL_LOAD) |
               FC_RUNTIME_CODE(ERROR_RUNTIME_DLL_SYMBOL);
    if (n->val == GUI_DRAW)
        return FC_RUNTIME_CODE(ERROR_WINDOW_OPERATION) | FC_RUNTIME_CODE(ERROR_RUNTIME_DLL_LOAD) |
               FC_RUNTIME_CODE(ERROR_RUNTIME_DLL_SYMBOL);
    if (n->val >= GUI_LINE && n->val <= GUI_PRESENT)
        return FC_RUNTIME_CODE(ERROR_WINDOW_OPERATION) | (n->val == GUI_TEXT ? text : 0);
    if (n->val == GUI_SET_FULLSCREEN)
        return FC_RUNTIME_CODE(ERROR_WINDOW_OPERATION) | FC_RUNTIME_CODE(ERROR_RUNTIME_DLL_SYMBOL);
    if (n->val == GUI_TITLE) return text | FC_RUNTIME_CODE(ERROR_WINDOW_OPERATION);
    if (n->val == GUI_NEXT || n->val == GUI_FRAMES || n->val == GUI_RUN || n->val == GUI_CLOSE) return FC_RUNTIME_CODE(ERROR_WINDOW_OPERATION);
    return 0;
}

static FcErrors fc_builtin_errors(Node *n)
{
    if(n->val>=BI_PLOT_LINE&&n->val<BI_GUI_OPEN)return FC_ALL_ERRORS;
    if(n->val>=BI_NET_BIN_ENCODE&&builtin_network(n->val))return FC_IO_ERROR_CODES;
    if(n->val>=BI_NET_ENCODE&&n->val<=BI_NET_B64_DECODE)return FC_IO_INVALID_DATA|FC_BIT(ERROR_IO_OUT_OF_RANGE);
    if(n->val>=BI_NET_JSON_PARSE&&n->val<=BI_NET_JSON_WRITE)return FC_IO_ERROR_CODES;
    if(n->val>=BI_NET_GET&&n->val<=BI_NET_UPLOAD)return FC_NET_ERRORS|FC_IO_ERROR_CODES;
    if (n->net_cleanup) return 0;
    if(n->val==BI_NET_DB_OPEN||n->val==BI_NET_DB_MEMORY)
        return FC_SQLITE_ERRORS|FC_RUNTIME_CODE(ERROR_RUNTIME_INDEX);
    if(n->val==BI_TIME_PARSE) return FC_RUNTIME_CODE(ERROR_RUNTIME_INVALID_INPUT);
    if(n->val==BI_MATH_DIGITS) return FC_RUNTIME_CODE(ERROR_RUNTIME_NON_FINITE_VALUE);
    if(n->val>=BI_TIME_DURATION&&n->val<=BI_TIME_FORMAT_SPAN)
        return FC_RUNTIME_CODE(ERROR_RUNTIME_INVALID_INPUT)|FC_RUNTIME_CODE(ERROR_RUNTIME_ARITHMETIC_OVERFLOW);
    if (n->net_method >= SO_CONNECT) return FC_NET_ERRORS | FC_IO_ERROR_CODES;
    if (builtin_network(n->val)) return FC_NET_ERRORS;
    if (numeric_builtin((int)n->val)||(builtin_is_random((int)n->val)&&random_operation((int)n->val)>=6))
        return FC_RUNTIME_CODE(ERROR_RUNTIME_EMPTY_COLLECTION) | FC_RUNTIME_CODE(ERROR_SHAPE_MISMATCH) | FC_RUNTIME_CODE(ERROR_SINGULAR_MATRIX) |
               FC_RUNTIME_CODE(ERROR_RANK_DEFICIENT) | FC_RUNTIME_CODE(ERROR_MATH_DOMAIN) | FC_RUNTIME_CODE(ERROR_RUNTIME_DIVISION_BY_ZERO) |
               FC_RUNTIME_CODE(ERROR_RUNTIME_NON_FINITE_VALUE) | FC_RUNTIME_CODE(ERROR_RUNTIME_ARITHMETIC_OVERFLOW);
    if (n->val == BI_CLAMP)
        return FC_RUNTIME_CODE(ERROR_RUNTIME_FAILURE) |
               (type_is_real(n->ty) ? FC_RUNTIME_CODE(ERROR_RUNTIME_NON_FINITE_VALUE) : 0);
    if (builtin_is_aggregate((int)n->val)) {
        FcErrors codes = n->val == BI_LIB_SUM ? 0 : FC_RUNTIME_CODE(ERROR_RUNTIME_EMPTY_COLLECTION);
        if (type_is_real(array_element(n->lhs->ty)))
            codes |= FC_RUNTIME_CODE(ERROR_RUNTIME_NON_FINITE_VALUE);
        if (n->val == BI_LIB_SUM || n->val == BI_LIB_MEAN)
            codes |= FC_RUNTIME_CODE(ERROR_RUNTIME_ARITHMETIC_OVERFLOW);
        return codes;
    } else if (builtin_node_may_raise(n)) {
        FcErrors codes = FC_IO_SYSTEM_ERRORS;
        if (n->val >= BI_CSV_READ && n->val <= BI_TABLE_JOIN) {
            int table = builtin_table_operation((int)n->val);
            if (table == TABLE_BUILTIN_PARSE || table == TABLE_BUILTIN_FORMAT)
                codes = FC_BIT(ERROR_IO_OUT_OF_RANGE);
            if (n->val >= BI_TABLE_COLUMN)
                codes = (FC_BIT(ERROR_IO_NOT_FOUND)) | (FC_BIT(ERROR_IO_OUT_OF_RANGE));
            codes |= FC_IO_INVALID_DATA;
        }
        return codes;
    }
    if (builtin_conversion_may_raise(n) && !is_const_expr(n))
        return FC_RUNTIME_CODE(ERROR_RUNTIME_CONVERSION);
    return 0;
}

static FcErrors fc_operator_errors(Node *n, FcState *state)
{
    long long value;
    if ((n->kind == ND_DIV || n->kind == ND_MOD) && type_is_integer(n->ty)) {
        if (!fc_integer(state, n->rhs, &value) || !value)
            return FC_RUNTIME_CODE(ERROR_RUNTIME_DIVISION_BY_ZERO);
    } else if (n->kind == ND_SHL || n->kind == ND_SHR) {
        if (!fc_integer(state, n->rhs, &value) || value < 0 || value >= integer_width(n->ty))
            return FC_RUNTIME_CODE(ERROR_RUNTIME_FAILURE);
    } else if (n->kind == ND_INT_PARSE || n->kind == ND_ENUM_CONVERT) {
        return FC_RUNTIME_CODE(ERROR_RUNTIME_CONVERSION);
    } else if ((n->kind==ND_ARRAY_COPY || n->kind==ND_ASSIGN || n->kind==ND_STORE) &&
               n->lhs && type_is_task(array_base(n->lhs->ty))) {
        return FC_RUNTIME_CODE(ERROR_SHAPE_MISMATCH);
    } else if (n->kind == ND_METHOD) {
        /* A borrowed array cannot be resized. Append also checks the limit. */
        FcErrors codes = FC_RUNTIME_CODE(ERROR_RUNTIME_FAILURE);
        if (n->val == AM_APPEND && type_is_task(array_base(n->lhs->ty))) codes |= FC_RUNTIME_CODE(ERROR_SHAPE_MISMATCH);
        if (n->val == AM_REMOVE_AT) codes |= FC_RUNTIME_CODE(ERROR_RUNTIME_INDEX);
        return codes;
    }
    return 0;
}

#include "../error-handling/codes.h"
static FcErrors fc_arm_codes(Node *arm, FcErrors remaining)
{
    if (!arm->lhs) return remaining & ~FC_TASK_CODE(1); /* Cancellation needs an explicit case. */
    FcErrors codes = 0;
    for (Node *p = arm->lhs; p; p = p->next) {
        for (unsigned domain=0;domain<5;++domain)
        for (unsigned code=1;code<32;++code) {
        if (error_classes[domain][code]!=p->val) continue;
        if (domain == ERROR_DOMAIN_IO && code <= ERROR_IO_INVALID_DATA)
            codes |= FC_BIT(code);
        if(domain==ERROR_DOMAIN_SQLITE && code<=FC_LAST_SQLITE) codes|=FC_SQLITE_CODE(code);
        if (domain == ERROR_DOMAIN_NET && code <= FC_LAST_NET) codes |= FC_NET_CODE(code);
        if (domain == ERROR_DOMAIN_RUNTIME && code <= ERROR_RUNTIME_LAST)
            codes |= FC_RUNTIME_CODE(code);
        if (domain == ERROR_DOMAIN_TASK && code <= FC_LAST_TASK) codes |= FC_TASK_CODE(code);
        }
    }
    return codes & remaining;
}

static FcErrors fc_effects(Node *list, FcErrors caught)
{
    FcErrors codes = 0;
    for (Node *n = list; n; n = n->next) {
        switch (n->kind) {
        case ND_TRY: {
            FcErrors rest = fc_effects(n->cond, caught) | fc_effects(n->lhs, caught) |
                            fc_effects(n->then, caught);
            for (Node *arm = n->els; arm; arm = arm->next) {
                if (arm->try_success) {
                    codes |= fc_effects(arm->then, caught);
                    continue;
                }
                FcErrors handled = fc_arm_codes(arm, rest);
                if (handled) codes |= fc_effects(arm->then, handled);
                rest &= ~handled;
            }
            codes |= rest | fc_effects(n->rhs, 0);
            continue;
        }
        case ND_THROW: codes |= caught; break;
        case ND_AWAIT: case ND_GROUP: case ND_INVOKE: codes |= FC_ALL_ERRORS; break;
        case ND_CALL: case ND_CONSTRUCT: case ND_MODEL_NEW: {
            Function *fn = n->kind == ND_MODEL_NEW ? type_model(n->ty)->default_builder : n->func;
            if (!fn->is_async) codes |= fc_info(fn)->effects;
            break;
        }
        case ND_GUI: codes |= fc_gui_errors(n); break;
        case ND_BUILTIN: codes |= fc_builtin_errors(n); break;
        case ND_INDEX: case ND_SLICE:
            if (!n->field) codes |= FC_RUNTIME_CODE(ERROR_RUNTIME_INDEX);
            break;
        case ND_MAP_OP:
            if (n->val == MAP_INDEX) codes |= FC_RUNTIME_CODE(ERROR_RUNTIME_KEY_NOT_FOUND);
            break;
        case ND_STORE:
            if (n->lhs->kind == ND_MAP_OP && n->val == UPDATE_SET) {
                codes |= fc_effects(n->lhs->lhs, caught) | fc_effects(n->lhs->rhs, caught) |
                         fc_effects(n->rhs, caught);
                continue;
            }
            break;
        case ND_TAGGED_ACCESS:
            if (n->val == TAGGED_VALUE || n->val == TAGGED_ERROR)
                codes |= FC_RUNTIME_CODE(result_error_type(n->lhs->ty) ?
                         ERROR_RUNTIME_INVALID_RESULT_ACCESS : ERROR_RUNTIME_EMPTY_OPTION);
            break;
        case ND_INPUT:
            if (!n->input_pattern || n->input_stmt) {
                codes |= FC_RUNTIME_CODE(ERROR_RUNTIME_END_OF_INPUT);
                if (n->ty != TY_STR || n->input_pattern)
                    codes |= FC_RUNTIME_CODE(ERROR_RUNTIME_INVALID_INPUT);
            }
            break;
        default: codes |= fc_operator_errors(n, NULL); break;
        }
        codes |= fc_effects(n->lhs, caught) | fc_effects(n->rhs, caught) |
                 fc_effects(n->cond, caught) | fc_effects(n->then, caught) |
                 fc_effects(n->els, caught) | fc_effects(n->init, caught) |
                 fc_effects(n->step, caught) | fc_effects(n->end, caught);
        for (InputField *field = n->fields; field; field = field->next)
            codes |= fc_effects(field->var, caught);
    }
    return codes;
}

static FcErrors fc_function_errors(Function *fn)
{
    if (!fn->dll) return fc_effects(fn->body, 0);
    FcErrors codes = FC_RUNTIME_CODE(ERROR_RUNTIME_DLL_LOAD) | FC_RUNTIME_CODE(ERROR_RUNTIME_DLL_SYMBOL);
    for (Var *p = fn->params; p; p = p->next)
        if (p->ty == TY_STR)
            codes |= FC_RUNTIME_CODE(ERROR_RUNTIME_DLL_INVALID_STRING) | FC_RUNTIME_CODE(ERROR_RUNTIME_DLL_ENCODING);
    return codes;
}
