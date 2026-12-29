/* Included by sgefc.c after sgaw.c. /customer/mod/sgaw_probe opts in at startup.
 * sgefc_disable or sgaw_disable wins. Reports live.json aw_probe only.
 * Never extend waits, issue SPI commands or change exposure settings. */

static struct aw_stats {
    int layer, result;
    unsigned ms, bytes, ok, rejected, interrupted;
} aw_stats;

struct aw_context {
    uintptr_t P;
    int layer;
    unsigned seq;
};

static int aw_current(void *arg)
{
    const struct aw_context *ctx = arg;
    uintptr_t P = ctx->P;
    if (!s_active || HW(W_PPTR) != P || HW(H_PSTATE) != 10 ||
        HI(P + W_LAYER) != ctx->layer || HB(P + W_STATE) != 2 ||
        HB(P + E_FLAG) || sgmx_active())
        return 0;
    pthread_mutex_lock(&efc_lock);
    int valid = !efc_inburst && efc_ready_seq == ctx->seq && !efc_cal_on;
    pthread_mutex_unlock(&efc_lock);
    return valid;
}

/* EFC worker only. Pin the last completed frame while the SPI tap uses the
 * other buffer. Discard frames captured before the current job. */
static int aw_probe_layer(uintptr_t P, int layer)
{
    if (HB(P + W_STATE) != 2 || HB(P + E_FLAG) || HW(H_PSTATE) != 10)
        return 0;
    pthread_mutex_lock(&efc_lock);
    if (efc_inburst && now_us() - efc_last_us >= 100000u)
        efc_finish_burst();
    int idx = efc_ready;
    if (!efc_cap || efc_inburst || efc_busy >= 0 || idx < 0 ||
        efc_ready_seq == efc_used_seq || efc_cal_on) {
        pthread_mutex_unlock(&efc_lock);
        return 0;
    }
    struct aw_context ctx = { P, layer, efc_ready_seq };
    efc_busy = idx;
    size_t n = efc_ready_len;
    pthread_mutex_unlock(&efc_lock);

    if (n > 0 && efc_buf[idx][0] == 0x00u)
        efc_buf[idx][0] = 0x80u;

    struct aw_plan plan;
    uint64_t start = now_us();
    enum aw_result result = aw_rehearse(efc_buf[idx], n, &aw_axis_ws, efc_out,
                                        EFC_OUT_BUF, &plan, aw_current, &ctx);
    unsigned ms = (unsigned)((now_us() - start) / 1000);
    pthread_mutex_lock(&efc_lock);
    efc_busy = -1;
    if (result == AW_COMPLETE || result == AW_INVALID)
        efc_used_seq = ctx.seq;
    aw_stats.layer = layer + 1;
    aw_stats.result = result;
    aw_stats.ms = ms;
    aw_stats.bytes = (unsigned)plan.transfer;
    if (result == AW_COMPLETE) aw_stats.ok++;
    else if (result == AW_INVALID) aw_stats.rejected++;
    else aw_stats.interrupted++;
    pthread_mutex_unlock(&efc_lock);
    return 1;
}
