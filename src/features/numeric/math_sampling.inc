/* Advance a private copy. A failed sample never commits a partial stream. */
static void nm_sampling(MathRequest *r)
{
    Word state[4], *target = (Word *)r->arg[5];
    int n = r->tag[2] ? (int)r->arg[2] : 1, normal = r->op == NM_NORMAL, shuffle = r->op == NM_SHUFFLE;
    Word source = shuffle ? *(Word *)r->arg[0] : r->arg[0];
    int size = normal ? 0 : nm_length(source);
    int replace = !r->tag[3] || r->arg[3];
    Q mean = normal && r->tag[0] ? nm_read(r->arg[0], W_DOUBLE) : 0;
    Q sd = normal && r->tag[1] ? nm_read(r->arg[1], W_DOUBLE) : 1;
    if (!finite_q(mean) || !finite_q(sd)) {
        r->status = NM_FINITE;
        return;
    }
    if (n < 0 || sd < 0) {
        r->status = NM_DOMAIN;
        return;
    }
    if (!normal && !shuffle && n && !size) {
        r->status = NM_EMPTY;
        return;
    }
    if (!normal && !shuffle && !replace && n > size) {
        r->status = NM_DOMAIN;
        return;
    }
    int draw = (normal ? (sd != 0 && n > 0) : (size > 1 && (shuffle || n)));
    if (draw && !r->flags) {
        r->flags = 1;
        return;
    }
    if (draw) {
        if (r->flags == 2)
            random_seed(state, r->arg[4]);
        else
            for (int j = 0; j < 4; j++)
                state[j] = target[j];
    }
    Samples *out = r->tag[2] ? nm_new(r, n) : 0;
    if (normal) {
        for (int j = 0; j < n; j++) {
            if (!sd)
                r->result = real_bits(mean, W_DOUBLE);
            else {
                Q u = ((Q)(random_word(state) >> 12) + 0.5) * power2(-52);
                Q v = (Q)(random_word(state) >> 11) * power2(-53), s, c;
                nm_sincos(2 * NM_PI_VALUE * v, &s, &c);
                Q z = real(real_bits(square_root(-2 * nm_log(u)) * c, W_DOUBLE), W_DOUBLE);
                if (!nm_fma(r, sd, z, mean)) {
                    r->status = NM_OVERFLOW;
                    nm_index(r, j);
                    return;
                }
            }
            if (out)
                out->data[j] = r->result.lo;
        }
    } else {
        Word *items = nm_data(source);
        if (shuffle) {
            for (int j = size - 1; j > 0; j--) {
                int k = (int)random_uniform(state, j + 1);
                Word temp = items[k];
                items[k] = items[j];
                items[j] = temp;
            }
        } else {
            Word *work = items;
            if (!replace && n) {
                work = nm_alloc(r, (Word)size * 8);
                for (int j = 0; j < size; j++)
                    work[j] = items[j];
            }
            for (int j = 0; j < n; j++) {
                int start = replace ? 0 : j;
                int k = start + (int)random_uniform(state, size - start);
                Word item = work[k];
                if (!replace)
                    work[k] = work[j];
                if (out)
                    out->data[j] = item;
                else
                    r->result.lo = item;
            }
        }
    }
    if (out)
        r->result.lo = (Word)out;
    if (draw) {
        for (int j = 0; j < 4; j++)
            target[j] = state[j];
        r->flags = 3;
    } else
        r->flags = 0;
}
