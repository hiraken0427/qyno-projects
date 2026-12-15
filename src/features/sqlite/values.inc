static int db_finite(Word bits, int tag) {
    Word mask = tag == W_HALF ? 0x7c00 : tag == W_FLOAT ? 0x7f800000 : 0x7ff0000000000000ULL;
    return (bits & mask) != mask;
}
static int db_bind(NetRequest *q, Database *db, void *stmt) {
    int count = DB(bind_parameter_count, stmt);
    if (count != (int)q->arg[10]) {
        db_error(q, D_PARAMS);
        return 0;
    }
    Word used = 0;
    for (int i = 1; i <= count; i++) {
        if (DB(bind_parameter_name, stmt, i)) {
            db_error(q, D_PARAMS);
            return 0;
        }
        int tag = ((const int *)q->schema)[i - 1], rc = 0;
        Word x = ((Word *)q->arg[9])[1 - i];
        int missing = 0;
        if (tag > DB_OPTION - 1024) {
            tag -= DB_OPTION;
            Vector *o = (Vector *)x;
            missing = !o || !o->v[0];
            if (!missing)
                x = o->v[1];
        }
        if (missing)
            rc = DB(bind_null, stmt, i);
        else if (tag == DB_STRING || tag == DB_CHAR || tag == DB_BINARY) {
            Word length = tag == DB_BINARY ? ((Vector *)x)->n : ((Bytes *)x)->n;
            if (length > 67108864 - used) {
                db_error(q, D_SIZE);
                return 0;
            }
            used += length;
            Bytes *b = tag == DB_BINARY ? packed(q, (Vector *)x) : (Bytes *)x;
            rc = tag == DB_BINARY ? DB(bind_blob, stmt, i, b->s, b->n, (void *)-1)
                                  : DB(bind_text, stmt, i, b->s, b->n, (void *)-1);
        } else if (tag == DB_BOOL)
            rc = DB(bind_int64, stmt, i, x != 0);
        else {
            WideRequest w = {.op = W_CONVERT, .ty = tag < 1000 ? -64 : W_DOUBLE, .from = tag};
            w.a = large_number(tag) ? *(WideBits *)x : (WideBits){x, 0};
            q->wide(&w);
            if (w.status) {
                db_error(q, D_RANGE);
                return 0;
            }
            if (tag < 1000)
                rc = DB(bind_int64, stmt, i, w.out.lo);
            else if (!db_finite(w.out.lo, W_DOUBLE)) {
                db_error(q, D_DATA);
                return 0;
            } else
                rc = DB(bind_double, stmt, i, ((Real){.u = w.out.lo}).d);
        }
        if (rc) {
            db_rc(q, rc);
            return 0;
        }
    }
    return 1;
}
static void db_value(NetRequest *q, Bytes *b, int kind) {
    int tag = (int)q->arg[11];
    int optional = tag > DB_OPTION - 1024;
    if (optional)
        tag -= DB_OPTION;
    if (!kind) {
        if (optional)
            q->result = option(q, 0, 0);
        else
            db_error(q, D_NULL);
        return;
    }
    Word value = 0;
    if (kind == DB_TEXT && (tag == DB_STRING || tag == DB_CHAR)) {
        if (tag == DB_CHAR) {
            WideRequest w = {.op = W_TEXT, .input = (char *)b->s + 1, .length = b->n - 1};
            q->wide(&w);
            if (w.status || w.used != 1) {
                db_error(q, D_TYPE);
                return;
            }
        }
        value = (Word)bytes(q, b->s + 1, b->n - 1);
    } else if (kind == DB_BLOB && tag == DB_BINARY)
        value = (Word)unpack(q, b->s + 1, b->n - 1);
    else if (b->n == 9 && (kind == DB_INT || kind == DB_REAL)) {
        Word x;
        copy(&x, b->s + 1, 8);
        if (tag == DB_BOOL && kind == DB_INT && x <= 1)
            value = x;
        else if (tag >= 3000 || (kind == DB_REAL && tag < 1000)) {
            db_error(q, D_TYPE);
            return;
        } else {
            WideRequest w = {.op = W_CONVERT, .ty = tag, .from = kind == DB_INT ? -64 : W_DOUBLE, .a = {x, 0}};
            q->wide(&w);
            if (w.status || (tag >= 1000 && !db_finite(w.out.lo, tag))) {
                db_error(q, D_RANGE);
                return;
            }
            if (kind == DB_INT && tag >= 1000) {
                WideRequest back = {.op = W_CONVERT, .ty = -64, .from = tag, .a = w.out};
                q->wide(&back);
                if (back.status || back.out.lo != x) {
                    db_error(q, D_RANGE);
                    return;
                }
            }
            if (large_number(tag)) {
                WideBits *v = alloc(q, 16);
                *v = w.out;
                value = (Word)v;
            } else
                value = w.out.lo;
        }
    } else {
        db_error(q, D_TYPE);
        return;
    }
    q->result = optional ? option(q, 1, value) : value;
}
