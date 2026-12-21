/* Read the two decimal components directly at their destination precision. */
static int read_pair(WideRequest *w, Pair *z)
{
    const char *s = w->input;
    int i = 0, n = w->length;
    for (int k = 0; k < 2; k++) {
        while (i < n && whitespace(s[i])) i++;
        if (k && (i == n || (s[i] != '+' && s[i] != '-'))) break;
        int neg = i < n && s[i] == '-';
        if (i < n && (neg || s[i] == '+')) i++;
        while (i < n && whitespace(s[i])) i++;
        int prefix = i < n && s[i] == 'i';
        i += prefix;
        int start = i;
        while (i < n && ((s[i] >= '0' && s[i] <= '9') || s[i] == '.')) i++;
        if (i > start && i < n && (s[i] == 'e' || s[i] == 'E')) {
            i++;
            if (i < n && (s[i] == '+' || s[i] == '-')) i++;
            while (i < n && s[i] >= '0' && s[i] <= '9') i++;
        }
        Q value = 1;
        if (!prefix || start != i) {
            WideRequest part = {.ty=component_tag(w->ty), .input=s+start, .length=i-start};
            int status = read_real(&part);
            if (status || part.used != i-start) return status ? status : 1;
            value = real(part.out, part.ty);
        }
        if (neg) value = -value;
        int suffix = !prefix && i < n && s[i] == 'i';
        i += suffix;
        w->used = i;
        if (prefix || suffix) { z->y = value; break; }
        if (k) return 1;
        z->x = value;
    }
    return 0;
}

static void pair_execute(WideRequest *w)
{
    MathRequest q = {0};
    q.to = w->ty; q.op = w->aux;
    if (w->op == W_PAIR_READ) {
        Pair z = {0};
        w->status = read_pair(w, &z);
        if (w->status) return;
        q.result = nm_pair(&q, z.x, z.y, q.to);
    } else {
        Pair a = complex_number(w->from) ? nm_get_pair(w->a.lo, w->from) : (Pair){real(w->a, w->from),0};
        switch (q.op) {
        case PAIR_CAST: q.result = nm_pair(&q,a.x,a.y,q.to); break;
        case PAIR_MAKE: q.result = nm_pair(&q,a.x,nm_read(w->b.lo,w->from),q.to); break;
        case PAIR_REAL: q.result = real_bits(a.x,q.to); break;
        case PAIR_IMAG: q.result = real_bits(a.y,q.to); break;
        case PAIR_MAG: q.result = real_bits(nm_abs(a.y),q.to); break;
        case PAIR_SIGN: q.result.lo = nm_sign(a.y); break;
        case PAIR_EQUAL: {
            Pair b = nm_get_pair(w->b.lo, w->from);
            q.result.lo = a.x == b.x && a.y == b.y;
            break;
        }
        default:
            q.arg[0] = w->a.lo; q.tag[0] = w->from;
            q.arg[1] = w->b.lo;
            if (q.op == NM_EPOW) q.tag[1] = -64;
            if (q.op >= NM_EADD && q.op <= NM_EDIV) q.tag[1] = w->from;
            nm_pair_operation(&q);
        }
    }
    if (q.status) w->status = q.status == NM_ZERO ? 3 : 2;
    w->out = q.result;
    if (q.to == NM_C256) *(WideBits *)w->buffer = q.imaginary;
}
