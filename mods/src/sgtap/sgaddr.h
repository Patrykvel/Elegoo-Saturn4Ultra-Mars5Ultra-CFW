/*
 * sgaddr.h - fixed addresses, structure offsets, and hardware capabilities of the stock
 * app (chitu), one profile per supported printer / board revision.
 *
 * Build-time target selection (auto-selected by tools/targets.py -> build_mod.sh -> build_sgtap.sh):
 *   (default) / -DSGTAP_TARGET_S4U16K_REVA   Saturn 4 Ultra 16K Rev A, V1.5.9  (zhinengpai-3dbs009)
 *   -DSGTAP_TARGET_S4U16K_REVB               Saturn 4 Ultra 16K Rev B, V1.5.7B (zhinengpai-3dbs009s)
 *   -DSGTAP_TARGET_S4U12K_REVA               Saturn 4 Ultra 12K Rev A, V1.5.3  (zhinengpai-3ds006)
 *   -DSGTAP_TARGET_S4U12K_REVB               Saturn 4 Ultra 12K Rev B, V1.5.4B (zhinengpai-3ds006s)
 *   -DSGTAP_TARGET_M5U_REVA                  Mars 5 Ultra Rev A,       V1.4.3  (zhinengpai-3ds006)
 *   -DSGTAP_TARGET_M5U_REVB                  Mars 5 Ultra Rev B,       V1.5.1B (zhinengpai-3ds006s)
 *
 * Hardware capability contract (feature modules check ONLY these SG_* macros, never model names):
 *   SG_HAS_HEATER       1 = built-in vat heater + tank_* fields in SG_MACH; 0 = no vat heater
 *   SG_HAS_CPL          1 = Custom Print Loop FSM RAM hook addresses verified; 0 = not yet ported
 *   SG_GAUGE_CS1237     1 = /dev/cs1237_device 40 Hz ADC (NRISE=4); 0 = /dev/ttyS1 5 Hz UART (NRISE=2)
 *   SG_GAUGE_K_DEFAULT  default uncalibrated counts/g (400.0 on CS1237 12K/M5U; 100.33 on 16K UART)
 *   SG_UV_PWM_FPGA      1 = Rev B FPGA UV PWM0 (read via SG_DSP_PWM_GET); 0 = Rev A SoC pwm0 sysfs
 *   SG_SPI_RAW_STREAM   1 = 2-byte {0xfe,...} cmds + raw chunks + SoC pwm1 fan; 0 = 0x3c packets + SPI fan
 *   SG_STREAM_MIRX/Y    1 = LCD RLE stream X/Y mirrored vs front view (independent of GOO raster order)
 *   SG_LCD_W / SG_LCD_H LCD pixel resolution; SG_LCD_MM_W / SG_LCD_MM_H physical area (mm)
 *   SG_RLE_MAXRUN       max run byte in SPI RLE stream (72 on 16K, 125 on 12K & Mars 5 Ultra)
 *   SG_Z_MAX_MM         physical Z-axis travel (220.0 on Saturn 4 Ultra, 165.0 on Mars 5 Ultra)
 *   SG_PEEL_PEAKMIN     min peel peak (g) clearing build-plate buoyancy (100 / 350 / 180)
 *   SG_FX_*             per-model factory Z/vat probe defaults for +3.0 mm Flex Plate compensation
 *
 * Optional safety override:
 *   -DSGTAP_READONLY=1   disable all stores into print struct P / live machine settings (observe-only)
 *
 * Every address and code-word signature table below is verified against the corresponding stock chitu
 * binary by tools/analysis/check_addrs.py (see docs/printers/). Every module still verifies its
 * code-word table at startup and switches itself off if any word differs from the running binary.
 */
#ifndef SGADDR_H
#define SGADDR_H

#ifndef SGTAP_READONLY
#define SGTAP_READONLY 0
#endif
#define SG_READONLY SGTAP_READONLY

#if defined(SGTAP_TARGET_M5U_REVB)
/* ---- Mars 5 Ultra Rev B (V1.5.1B, zhinengpai-3ds006s) ---- */
#define SG_BOARD          "Mars 5 Ultra Rev B V1.5.1B"
#define SG_HAS_HEATER     0
#define SG_HAS_CPL        1
#define SG_FSM_PROBE_OFF  0x50u           /* P + 0x4c + 4: PROBE handler ptr in heap RAM */
#define SG_FSM_LEVEL_OFF  0x60u           /* P + 0x5c + 4: LEVEL handler ptr in heap RAM */
#define SG_FSM_S1_SLOT    0x8cu           /* P + 0x8c: STAGE1 state slot for fsm_transition */
#define SG_FSM_S1_OFF     0x90u           /* P + 0x8c + 4: STAGE1 handler ptr in heap RAM */
#define SG_FSM_S2_OFF     0xa0u           /* P + 0x9c + 4: STAGE2 handler ptr in heap RAM */
#define SG_FSM_S3_OFF     0xb0u           /* P + 0xac + 4: STAGE3 handler ptr in heap RAM */
#define SG_FSM_PROBE_FN   0x73ef0u
#define SG_FSM_LEVEL_FN   0x73d88u
#define SG_FSM_S1_FN      0x76118u
#define SG_FSM_S2_FN      0x77040u
#define SG_FSM_S3_FN      0x7302cu
#define SG_FSM_TRANS      0xca814u        /* void fsm_transition(void *fsm, void *state_slot) */
#define SG_AXIS_IDLE      0x50164u        /* int axis_is_idle(int axis): 0=Z, 1=Tilt */
#define SG_PO_WAC         0x244u          /* P + 0x244: Wait After Cure (float ms) */
#define SG_PO_WAL         0x248u          /* P + 0x248: Wait After Lift (float ms) */
#define SG_PO_S3_SUB      0x2f2u          /* P + 0x2f2: STAGE3 sub-state (1..5) */
#define SG_PO_S3_T0       0x308u          /* P + 0x308: STAGE3 u64 ms timestamp */
#define SG_LCD_CMD        0x7ca14u        /* int lcd_cmd(uint8_t cmd): 8 = commit frame */
#define SG_LCD_COMMIT_CMD 8u              /* 0x08 on raw-stream 12K/M5U */
#define SG_FAN_CTRL       0x7b61cu        /* void fan_ctrl(int mode): 2 = exposing, 1 = idle */
#define SG_GAUGE_CS1237   1
#define SG_UV_PWM_FPGA    1
#define SG_SPI_RAW_STREAM 1
#define SG_STREAM_MIRX    1
#define SG_STREAM_MIRY    1
#define SG_LCD_W          8520u
#define SG_LCD_H          4320u
#define SG_LCD_MM_W       153.36
#define SG_LCD_MM_H       77.76
#define SG_RLE_MAXRUN     125u
#define SG_Z_MAX_MM       165.0
#define SG_PEEL_PEAKMIN   180.0
#define SG_FX_LEV_A       2.5
#define SG_FX_LEV_B       (-2.5)
#define SG_FX_DET_A       35.0
#define SG_FX_DET_B       2.5
#define SG_FX_LINE_MAX    21.0
#define SG_FX_LINE_MIN    3.0
#define SG_FX_RES_STD     50.0
#define SG_FX_RES_FLEX    110.2
#define SG_UISLEEP        1
#define SG_U_LOOP         0x18898u
#define SG_U_BACK         0x188a0u
#define SG_U_STUB         0x2b66b0u
#define SG_U_PLT          0x18598u
#define SG_GP1_A          0u
#define SG_GP2_A          0u
#define SG_TILT_PORTED    1
#define SG_T_OBJS         0x2f3aa8u
#define SG_T_OPS_ROM      0x2065d4u
#define SG_T_MUTEX        0x396018u
#define SG_T_WREG         0x7dfc0u
#define SG_T_RREG         0x7e0d4u
#define SG_T_MOVE         0x7e660u
#define SG_B_QUEUE        0x2f29d0u
#define SG_B_QSEND        0xdece0u
#define SG_TR_CUR         0x2f2a98u
#define SG_TR_FLAG        0x2d73c9u
#define SG_PPTR           0x2e04d8u
#define SG_PSTATE         0x2f7434u
#define SG_MACH           0x394550u
#define SG_UI             0x394930u
#define SG_UI_EMODE       0xa68u
#define SG_MS_LEVEL       0x1f8u
#define SG_MS_FOREIGN     0x204u
#define SG_Z_PTR          0x2eeee4u
#define SG_Z_MOVE         0x4f104u
#define SG_Z_STOP         0x4f0a0u
#define SG_Z_ARMED        0x2f2a4cu
#define SG_SAVE_MACH      0x638e4u
#define SG_SAVE_UI        0x63918u
#define SG_T_PROF         0x394660u
#define SG_T_PROFPTR      0x2f2840u
#define SG_PO_HDR         0xf8
#define SG_PO_BOT         0x100
#define SG_PO_TRANS       0x104
#define SG_PO_ZT          0x210
#define SG_PO_THK         0x218
#define SG_PO_UV          0x238
#define SG_PO_EXPO        0x23c
#define SG_PO_EXTRA       0x240
#define SG_PO_WAIT        0x24c
#define SG_PO_LAYER       0x29c
#define SG_PO_STATE       0x2f3
#define SG_PO_FLAG        0x2f4
#define SG_PO_START       0x300
#define SG_PO_XSTART      0x310
#define SG_RAMP           0x7b2a0u
#define SG_RAMP_W1        0xe3024a98u
#define SG_RAMP_W3        0xe3045550u
#define SG_DSP_MUTEX      0x396000u
#define SG_DSP_CHAN       0x7c960u
#define SG_DSP_PWM        0x81894u
#define SG_DSP_PWM_FREQ   0x81874u
#define SG_DSP_PWM_GET    0x818c4u
#define SG_PWM_UV_CH      3
#define SG_PWM_FAN_CH     2
#define SG_MS_FAN_FREQ    0xccu
#define SG_MS_FAN_PWM     0xe0u
#define SG_UV_TEMP        0x2f3bbcu
#define SG_MX_UVON        0x7b6a4u

static const struct { uint32_t a, w; } fan_sig_target[] = {
    {0x81874, 0xe3510000}, {0x81878, 0xda000003}, {0x8187c, 0xe30733fc},
    {0x81894, 0xe3510000}, {0x81898, 0xba000003}, {0x8189c, 0xe30733fc},
    {0x818c4, 0xe30733fc}, {0x818c8, 0xe340302d}, {0x818cc, 0xe7930180},
    {0x832c8, 0xe3033ab0}, {0x832cc, 0xe340302f}, {0x832d4, 0xed938a43},
    {0x7b66c, 0xedd37a38}, {0x7b670, 0xe3a00002}, {0x7b690, 0xea00187f},
};

static const struct { uint32_t a, w; } dsp_sig_target[] = {
    {0x7c960, 0xe92d4070}, {0x7c964, 0xe30351f0}, {0x7c968, 0xe340502f},
    {0x7ca14, 0xe92d4030}, {0x7ca18, 0xe3064000}, {0x7ca20, 0xe3404039},
    {0x81894, 0xe3510000}, {0x81898, 0xba000003}, {0x8189c, 0xe30733fc},
    {0x818c4, 0xe30733fc}, {0x818c8, 0xe340302d}, {0x818cc, 0xe7930180},
    {0x7b6a4, 0xe3500001}, {0x7b6a8, 0x9a00000a}, {0x7b6ac, 0xe3500002},
    {0x77774, 0xedd47a8e}, {0x77778, 0xe3a00002}, {0x77788, 0xeb000fc5},
};

static const struct { uint32_t a, w; } e_sig_target[] = {
    {0x770cc, 0xe3045930}, {0x770d0, 0xe3405039}, {0x770d4, 0xe5953a68}, {0x770d8, 0xe3730001}, {0x770dc, 0x0a00004b},
    {0x77210, 0xeb014938}, {0x77214, 0xe2843e31}, {0x77218, 0xe1c320d0}, {0x7721c, 0xe0500002}, {0x77220, 0xe0c11003},
    {0x77224, 0xebfe835c}, {0x77228, 0xedd47a8f}, {0x7722c, 0xee070a10}, {0x77230, 0xeeb47ae7}, {0x77234, 0xeef1fa10},
    {0x77238, 0xdaffff91},
};
static const struct { uint32_t a, w; } zl_sig_target[] = {
    {0x736b8, 0xedd47a8b}, {0x736bc, 0xed940a82}, {0x736c4, 0xedd40a8a}, {0x736e4, 0xe3a01000}, {0x736ec, 0xebff6e84},
    {0x766ec, 0xedd60a2b}, {0x7670c, 0xed940a84}, {0x76710, 0xebff627b},
};
static const struct { uint32_t a, w; } w_sig_target[] = {
    {0x76918, 0xeb014b76}, {0x7691c, 0xe3a03002}, {0x76920, 0xe5c432f3}, {0x76924, 0xe5840300}, {0x76928, 0xe5841304},
    {0x770b4, 0xe5d432f3}, {0x770b8, 0xe3530002}, {0x770bc, 0x0a0000f1}, {0x77488, 0xe3043550}, {0x7748c, 0xe3403039},
    {0x77490, 0xed9f7a11}, {0x77494, 0xedd37a62}, {0x77498, 0xeef47ac7}, {0x7749c, 0xeef1fa10}, {0x774e0, 0xed948a93},
    {0x774e4, 0xeb014883}, {0x774e8, 0xe2843c03}, {0x774ec, 0xe1c320d0}, {0x774f0, 0xe0500002}, {0x774f4, 0xe0c11003},
    {0x774f8, 0xebfe82a7}, {0x774fc, 0xedd47a90}, {0x77500, 0xee787a27}, {0x77504, 0xee070a10}, {0x77508, 0xeeb47ae7},
    {0x73124, 0xe59420f8}, {0x73128, 0xe594329c}, {0x7312c, 0xe2822a01}, {0x73130, 0xe2833001}, {0x73134, 0xe5922010},
    {0x73138, 0xe1530002},
};
static const struct { uint32_t a, w; } h_sig_target[] = {
    {0x4f104, 0xe92d43f0}, {0x4f108, 0xe30e4ee4}, {0x4f10c, 0xe340402e}, {0x4f110, 0xeef70ac0}, {0x4f0a0, 0xe30e3ee4},
    {0x4f0a4, 0xe340302e}, {0x4f0a8, 0xe92d4070}, {0x4f0ac, 0xe1a06000}, {0x638e4, 0xe92d4070}, {0x638e8, 0xe3024404},
    {0x638f8, 0xe3000074}, {0x638fc, 0xe3400034}, {0x63900, 0xebfffa8c}, {0x63914, 0xe8bd8070}, {0x63918, 0xe92d4070},
    {0x6391c, 0xe3024404}, {0x6392c, 0xe30f0870}, {0x63930, 0xe3400033}, {0x63934, 0xebfffed0}, {0x63948, 0xe8bd8070},
    {0xb4404, 0xe3073430}, {0xb4408, 0xe340302f}, {0xb440c, 0xe5930004}, {0xb4410, 0xe12fff1e},
    {0x7aae8, 0xe5845054}, {0x7aaec, 0xe5843050},
};
static const struct { uint32_t a, w; } t_sig_target[] = {
    {0x7e660, 0xe92d41f0}, {0x7e664, 0xe3045550}, {0x7e674, 0xe3060018}, {0x7e678, 0xe3400039},
    {0x7e748, 0xe3a01021}, {0x7e750, 0xebfffe5f}, {0x7e758, 0xe3a0102d}, {0x7e760, 0xe0882002},
    {0x7e764, 0xebfffe15}, {0x7e770, 0xe3a01027}, {0x7e774, 0xebfffe11}, {0x7e778, 0xe3570000},
    {0x7e780, 0xe3a0102c}, {0x7e79c, 0xe3060018}, {0x7e7a0, 0xe3400039}, {0x7e7b0, 0xe3012999},
    {0x7e7b4, 0xe3a0102c}, {0x7e7bc, 0xebfffdff}, {0x7dfc0, 0xe92d4ff0}, {0x7dfc4, 0xe24dd02c},
    {0x7dfc8, 0xe6ef3072}, {0x7dfcc, 0xe1a0bc22}, {0x7dfd0, 0xe3818080}, {0x7e0d4, 0xe92d4ff0},
    {0x7e0d8, 0xe24dd06c}, {0x7e0dc, 0xe1a09001}, {0x7e0e0, 0xe1a0b002}, {0x7e0e4, 0xe58d203c},
    {0x7e18c, 0xe359006f}, {0x7e190, 0x13590035}, {0x7e194, 0xe2492021}, {0x7e198, 0x03a03001},
    {0x7e19c, 0x13a03000}, {0x7e1a0, 0xe3520001}, {0x7e1a4, 0x93833001}, {0x7e1a8, 0xe153000a},
    {0x7e1ac, 0x1a000049}, {0x82f40, 0xe1853006}, {0x82f44, 0xe3570001}, {0x82f48, 0x03530000},
    {0x82f4c, 0x0a000009}, {0x82f50, 0xe598c018}, {0x82f54, 0xe1a03007}, {0x82f58, 0xe1a02006},
    {0x82f5c, 0xe1a01005}, {0x82f60, 0xe1a00004}, {0x82f64, 0xe59ce00c}, {0x82f68, 0xe1a0c00e},
    {0x82f6c, 0xe28dd010}, {0x82f70, 0xe8bd41f0}, {0x82f74, 0xe12fff1c}, {0x2065d4, 0x0007e338},
    {0x2065d8, 0x00000000}, {0x2065dc, 0x0007e620}, {0x2065e0, 0x0007e660}, {0x2065e4, 0x0007e804},
    {0x2065e8, 0x0007e864}, {0x2065ec, 0x0007e944}, {0x2065f0, 0x0007e97c}, {0x2065f4, 0x0007e974},
    {0x2065f8, 0x00000000}, {0x2065fc, 0x00000000}, {0x206600, 0x0007e8c0}, {0x206604, 0x0007e7c4},
    {0x206608, 0x0007ea44}, {0x20660c, 0x0007eb30},
};
static const struct { uint32_t a, w; } tp_sig_target[] = {
    {0x76f64, 0xe59f2024}, {0x76f68, 0xe3023840}, {0x76f6c, 0xe340302f}, {0x76f70, 0xe5832000},
    {0x76f90, 0x00394660}, {0x76f94, 0x00394698}, {0x733ec, 0xe3027840}, {0x733f0, 0xe340702f},
    {0x733fc, 0xe597c000}, {0x6109c, 0xedd44a44}, {0x61148, 0xe5946144}, {0x7a414, 0xe3043550},
    {0x7a418, 0xe3403039}, {0x7a41c, 0xe593c0ec}, {0x7a438, 0xe5dee012}, {0x7a450, 0xe30239d0},
    {0x7a46c, 0xe5930000}, {0x7a47c, 0xeb019217},
};
static const struct { uint32_t a, w; } tr_sig_target[] = {
    {0x7b2a4, 0xe3024a98}, {0x7b2a8, 0xe340402f}, {0x7b2ac, 0xe3045550}, {0x7b2b0, 0xe3405039},
    {0x7b2b4, 0xe5d42000}, {0x7b2b8, 0xe5d41001}, {0x7b2c4, 0xe5d52102}, {0x7b2d0, 0xe5d43000},
    {0x7b2d4, 0xe5d52101}, {0x7b2dc, 0x030733c8}, {0x7b2e0, 0x0340302d},
};
static const struct { uint32_t a, w; } cpl_sig_target[] = {
    {0x7550c, 0xe3062118}, {0x75518, 0xe284008c}, {0x75528, 0xe3072040}, {0x75534, 0xe284009c},
    {0x75544, 0xe303202c}, {0x75550, 0xe28400ac}, {0x73ef0, 0xe5913000}, {0x73ef4, 0xe92d4070},
    {0x73d88, 0xe5913000}, {0x73d8c, 0xe92d4070}, {0x76118, 0xe92d4ff0}, {0x76124, 0xe5913000},
    {0x77040, 0xe92d43f0}, {0x7704c, 0xe5913000}, {0x7302c, 0xe5913000}, {0x73030, 0xe92d40f0},
    {0xca814, 0xe92d43f0}, {0xca818, 0xe1a06000}, {0xca81c, 0xe590e008}, {0x50164, 0xe30e3ee4},
    {0x50168, 0xe340302e}, {0x7b61c, 0xe3043550}, {0x7b620, 0xe3403039}, {0x7b624, 0xe5d320f1},
    {0x7ca14, 0xe92d4030}, {0x7ca18, 0xe3064000},
};

#elif defined(SGTAP_TARGET_M5U_REVA)
/* ---- Mars 5 Ultra Rev A (V1.4.3, zhinengpai-3ds006) ---- */
#define SG_BOARD          "Mars 5 Ultra Rev A V1.4.3"
#define SG_HAS_HEATER     0
#define SG_HAS_CPL        1
#define SG_FSM_PROBE_OFF  0x50u           /* P + 0x4c + 4: PROBE handler ptr in heap RAM */
#define SG_FSM_LEVEL_OFF  0x60u           /* P + 0x5c + 4: LEVEL handler ptr in heap RAM */
#define SG_FSM_S1_SLOT    0x8cu           /* P + 0x8c: STAGE1 state slot for fsm_transition */
#define SG_FSM_S1_OFF     0x90u           /* P + 0x8c + 4: STAGE1 handler ptr in heap RAM */
#define SG_FSM_S2_OFF     0xa0u           /* P + 0x9c + 4: STAGE2 handler ptr in heap RAM */
#define SG_FSM_S3_OFF     0xb0u           /* P + 0xac + 4: STAGE3 handler ptr in heap RAM */
#define SG_FSM_PROBE_FN   0x73e88u
#define SG_FSM_LEVEL_FN   0x73d20u
#define SG_FSM_S1_FN      0x760b0u
#define SG_FSM_S2_FN      0x76fd8u
#define SG_FSM_S3_FN      0x72fc4u
#define SG_FSM_TRANS      0xca7acu        /* void fsm_transition(void *fsm, void *state_slot) */
#define SG_AXIS_IDLE      0x50164u        /* int axis_is_idle(int axis): 0=Z, 1=Tilt */
#define SG_PO_WAC         0x244u          /* P + 0x244: Wait After Cure (float ms) */
#define SG_PO_WAL         0x248u          /* P + 0x248: Wait After Lift (float ms) */
#define SG_PO_S3_SUB      0x2f2u          /* P + 0x2f2: STAGE3 sub-state (1..5) */
#define SG_PO_S3_T0       0x308u          /* P + 0x308: STAGE3 u64 ms timestamp */
#define SG_LCD_CMD        0x7c9acu        /* int lcd_cmd(uint8_t cmd): 8 = commit frame */
#define SG_LCD_COMMIT_CMD 8u              /* 0x08 on raw-stream 12K/M5U */
#define SG_FAN_CTRL       0x7b5b4u        /* void fan_ctrl(int mode): 2 = exposing, 1 = idle */
#define SG_GAUGE_CS1237   1
#define SG_UV_PWM_FPGA    0
#define SG_SPI_RAW_STREAM 1
#define SG_STREAM_MIRX    1
#define SG_STREAM_MIRY    1
#define SG_LCD_W          8520u
#define SG_LCD_H          4320u
#define SG_LCD_MM_W       153.36
#define SG_LCD_MM_H       77.76
#define SG_RLE_MAXRUN     125u
#define SG_Z_MAX_MM       165.0
#define SG_PEEL_PEAKMIN   180.0
#define SG_FX_LEV_A       2.5
#define SG_FX_LEV_B       (-2.5)
#define SG_FX_DET_A       35.0
#define SG_FX_DET_B       2.5
#define SG_FX_LINE_MAX    21.0
#define SG_FX_LINE_MIN    3.0
#define SG_FX_RES_STD     50.0
#define SG_FX_RES_FLEX    110.2
#define SG_UISLEEP        1
#define SG_U_LOOP         0x18894u
#define SG_U_BACK         0x1889cu
#define SG_U_STUB         0x2b6628u
#define SG_U_PLT          0x18598u
#define SG_GP1_A          0u
#define SG_GP2_A          0u
#define SG_TILT_PORTED    1
#define SG_T_OBJS         0x2f2aa8u
#define SG_T_OPS_ROM      0x20656cu
#define SG_T_MUTEX        0x395018u
#define SG_T_WREG         0x7df58u
#define SG_T_RREG         0x7e06cu
#define SG_T_MOVE         0x7e5f8u
#define SG_B_QUEUE        0x2f19d0u
#define SG_B_QSEND        0xdec78u
#define SG_TR_CUR         0x2f1a98u
#define SG_TR_FLAG        0x2d63c9u
#define SG_PPTR           0x2df4d8u
#define SG_PSTATE         0x2f6434u
#define SG_MACH           0x393550u
#define SG_UI             0x393930u
#define SG_UI_EMODE       0xa68u
#define SG_MS_LEVEL       0x1f8u
#define SG_MS_FOREIGN     0x204u
#define SG_Z_PTR          0x2edee4u
#define SG_Z_MOVE         0x4f104u
#define SG_Z_STOP         0x4f0a0u
#define SG_Z_ARMED        0x2f1a4cu
#define SG_SAVE_MACH      0x6387cu
#define SG_SAVE_UI        0x638b0u
#define SG_T_PROF         0x393660u
#define SG_T_PROFPTR      0x2f1840u
#define SG_PO_HDR         0xf8
#define SG_PO_BOT         0x100
#define SG_PO_TRANS       0x104
#define SG_PO_ZT          0x210
#define SG_PO_THK         0x218
#define SG_PO_UV          0x238
#define SG_PO_EXPO        0x23c
#define SG_PO_EXTRA       0x240
#define SG_PO_WAIT        0x24c
#define SG_PO_LAYER       0x29c
#define SG_PO_STATE       0x2f3
#define SG_PO_FLAG        0x2f4
#define SG_PO_START       0x300
#define SG_PO_XSTART      0x310
#define SG_RAMP           0x7b238u
#define SG_RAMP_W1        0xe3014a98u
#define SG_RAMP_W3        0xe3035550u
#define SG_DSP_MUTEX      0x395000u
#define SG_DSP_CHAN       0x7c8f8u
#define SG_DSP_PWM        0x8182cu
#define SG_DSP_PWM_FREQ   0x8180cu
#define SG_DSP_PWM_GET    0x8185cu
#define SG_PWM_UV_CH      3
#define SG_PWM_FAN_CH     2
#define SG_MS_FAN_FREQ    0xccu
#define SG_MS_FAN_PWM     0xe0u
#define SG_UV_TEMP        0x2f2bbcu
#define SG_MX_UVON        0x7b63cu

static const struct { uint32_t a, w; } fan_sig_target[] = {
    {0x8180c, 0xe3510000}, {0x81810, 0xda000003}, {0x81814, 0xe30633fc},
    {0x8182c, 0xe3510000}, {0x81830, 0xba000003}, {0x81834, 0xe30633fc},
    {0x8185c, 0xe30633fc}, {0x81860, 0xe340302d}, {0x81864, 0xe7930180},
    {0x83260, 0xe3023ab0}, {0x83264, 0xe340302f}, {0x8326c, 0xed938a43},
    {0x7b604, 0xedd37a38}, {0x7b608, 0xe3a00002}, {0x7b628, 0xea00187f},
};

static const struct { uint32_t a, w; } dsp_sig_target[] = {
    {0x7c8f8, 0xe92d4070}, {0x7c8fc, 0xe30251f0}, {0x7c900, 0xe340502f},
    {0x7c9ac, 0xe92d4030}, {0x7c9b0, 0xe3054000}, {0x7c9b8, 0xe3404039},
    {0x8182c, 0xe3510000}, {0x81830, 0xba000003}, {0x81834, 0xe30633fc},
    {0x8185c, 0xe30633fc}, {0x81860, 0xe340302d}, {0x81864, 0xe7930180},
    {0x7b63c, 0xe3500001}, {0x7b640, 0x9a00000a}, {0x7b644, 0xe3500002},
    {0x7770c, 0xedd47a8e}, {0x77710, 0xe3a00002}, {0x77720, 0xeb000fc5},
};

static const struct { uint32_t a, w; } e_sig_target[] = {
    {0x77064, 0xe3035930}, {0x77068, 0xe3405039}, {0x7706c, 0xe5953a68}, {0x77070, 0xe3730001}, {0x77074, 0x0a00004b},
    {0x771a8, 0xeb014938}, {0x771ac, 0xe2843e31}, {0x771b0, 0xe1c320d0}, {0x771b4, 0xe0500002}, {0x771b8, 0xe0c11003},
    {0x771bc, 0xebfe8376}, {0x771c0, 0xedd47a8f}, {0x771c4, 0xee070a10}, {0x771c8, 0xeeb47ae7}, {0x771cc, 0xeef1fa10},
    {0x771d0, 0xdaffff91},
};
static const struct { uint32_t a, w; } zl_sig_target[] = {
    {0x73650, 0xedd47a8b}, {0x73654, 0xed940a82}, {0x7365c, 0xedd40a8a}, {0x7367c, 0xe3a01000}, {0x73684, 0xebff6e9e},
    {0x76684, 0xedd60a2b}, {0x766a4, 0xed940a84}, {0x766a8, 0xebff6295},
};
static const struct { uint32_t a, w; } w_sig_target[] = {
    {0x768b0, 0xeb014b76}, {0x768b4, 0xe3a03002}, {0x768b8, 0xe5c432f3}, {0x768bc, 0xe5840300}, {0x768c0, 0xe5841304},
    {0x7704c, 0xe5d432f3}, {0x77050, 0xe3530002}, {0x77054, 0x0a0000f1}, {0x77420, 0xe3033550}, {0x77424, 0xe3403039},
    {0x77428, 0xed9f7a11}, {0x7742c, 0xedd37a62}, {0x77430, 0xeef47ac7}, {0x77434, 0xeef1fa10}, {0x77478, 0xed948a93},
    {0x7747c, 0xeb014883}, {0x77480, 0xe2843c03}, {0x77484, 0xe1c320d0}, {0x77488, 0xe0500002}, {0x7748c, 0xe0c11003},
    {0x77490, 0xebfe82c1}, {0x77494, 0xedd47a90}, {0x77498, 0xee787a27}, {0x7749c, 0xee070a10}, {0x774a0, 0xeeb47ae7},
    {0x730bc, 0xe59420f8}, {0x730c0, 0xe594329c}, {0x730c4, 0xe2822a01}, {0x730c8, 0xe2833001}, {0x730cc, 0xe5922010},
    {0x730d0, 0xe1530002},
};
static const struct { uint32_t a, w; } h_sig_target[] = {
    {0x4f104, 0xe92d43f0}, {0x4f108, 0xe30d4ee4}, {0x4f10c, 0xe340402e}, {0x4f110, 0xeef70ac0}, {0x4f0a0, 0xe30d3ee4},
    {0x4f0a4, 0xe340302e}, {0x4f0a8, 0xe92d4070}, {0x4f0ac, 0xe1a06000}, {0x6387c, 0xe92d4070}, {0x63880, 0xe3014404},
    {0x63890, 0xe30f0074}, {0x63894, 0xe3400033}, {0x63898, 0xebfffa8c}, {0x638ac, 0xe8bd8070}, {0x638b0, 0xe92d4070},
    {0x638b4, 0xe3014404}, {0x638c4, 0xe30e0870}, {0x638c8, 0xe3400033}, {0x638cc, 0xebfffed0}, {0x638e0, 0xe8bd8070},
    {0xb439c, 0xe3063430}, {0xb43a0, 0xe340302f}, {0xb43a4, 0xe5930004}, {0xb43a8, 0xe12fff1e},
    {0x7aa80, 0xe5845054}, {0x7aa84, 0xe5843050},
};
static const struct { uint32_t a, w; } t_sig_target[] = {
    {0x7e5f8, 0xe92d41f0}, {0x7e5fc, 0xe3035550}, {0x7e60c, 0xe3050018}, {0x7e610, 0xe3400039},
    {0x7e6e0, 0xe3a01021}, {0x7e6e8, 0xebfffe5f}, {0x7e6f0, 0xe3a0102d}, {0x7e6f8, 0xe0882002},
    {0x7e6fc, 0xebfffe15}, {0x7e708, 0xe3a01027}, {0x7e70c, 0xebfffe11}, {0x7e710, 0xe3570000},
    {0x7e718, 0xe3a0102c}, {0x7e734, 0xe3050018}, {0x7e738, 0xe3400039}, {0x7e748, 0xe3012999},
    {0x7e74c, 0xe3a0102c}, {0x7e754, 0xebfffdff}, {0x7df58, 0xe92d4ff0}, {0x7df5c, 0xe24dd02c},
    {0x7df60, 0xe6ef3072}, {0x7df64, 0xe1a0bc22}, {0x7df68, 0xe3818080}, {0x7e06c, 0xe92d4ff0},
    {0x7e070, 0xe24dd06c}, {0x7e074, 0xe1a09001}, {0x7e078, 0xe1a0b002}, {0x7e07c, 0xe58d203c},
    {0x7e124, 0xe359006f}, {0x7e128, 0x13590035}, {0x7e12c, 0xe2492021}, {0x7e130, 0x03a03001},
    {0x7e134, 0x13a03000}, {0x7e138, 0xe3520001}, {0x7e13c, 0x93833001}, {0x7e140, 0xe153000a},
    {0x7e144, 0x1a000049}, {0x82ed8, 0xe1853006}, {0x82edc, 0xe3570001}, {0x82ee0, 0x03530000},
    {0x82ee4, 0x0a000009}, {0x82ee8, 0xe598c018}, {0x82eec, 0xe1a03007}, {0x82ef0, 0xe1a02006},
    {0x82ef4, 0xe1a01005}, {0x82ef8, 0xe1a00004}, {0x82efc, 0xe59ce00c}, {0x82f00, 0xe1a0c00e},
    {0x82f04, 0xe28dd010}, {0x82f08, 0xe8bd41f0}, {0x82f0c, 0xe12fff1c}, {0x20656c, 0x0007e2d0},
    {0x206570, 0x00000000}, {0x206574, 0x0007e5b8}, {0x206578, 0x0007e5f8}, {0x20657c, 0x0007e79c},
    {0x206580, 0x0007e7fc}, {0x206584, 0x0007e8dc}, {0x206588, 0x0007e914}, {0x20658c, 0x0007e90c},
    {0x206590, 0x00000000}, {0x206594, 0x00000000}, {0x206598, 0x0007e858}, {0x20659c, 0x0007e75c},
    {0x2065a0, 0x0007e9dc}, {0x2065a4, 0x0007eac8},
};
static const struct { uint32_t a, w; } tp_sig_target[] = {
    {0x76efc, 0xe59f2024}, {0x76f00, 0xe3013840}, {0x76f04, 0xe340302f}, {0x76f08, 0xe5832000},
    {0x76f28, 0x00393660}, {0x76f2c, 0x00393698}, {0x73384, 0xe3017840}, {0x73388, 0xe340702f},
    {0x73394, 0xe597c000}, {0x61034, 0xedd44a44}, {0x610e0, 0xe5946144}, {0x7a3ac, 0xe3033550},
    {0x7a3b0, 0xe3403039}, {0x7a3b4, 0xe593c0ec}, {0x7a3d0, 0xe5dee012}, {0x7a3e8, 0xe30139d0},
    {0x7a404, 0xe5930000}, {0x7a414, 0xeb019217},
};
static const struct { uint32_t a, w; } tr_sig_target[] = {
    {0x7b23c, 0xe3014a98}, {0x7b240, 0xe340402f}, {0x7b244, 0xe3035550}, {0x7b248, 0xe3405039},
    {0x7b24c, 0xe5d42000}, {0x7b250, 0xe5d41001}, {0x7b25c, 0xe5d52102}, {0x7b268, 0xe5d43000},
    {0x7b26c, 0xe5d52101}, {0x7b274, 0x030633c8}, {0x7b278, 0x0340302d},
};
static const struct { uint32_t a, w; } cpl_sig_target[] = {
    {0x754a4, 0xe30620b0}, {0x754b0, 0xe284008c}, {0x754c0, 0xe3062fd8}, {0x754cc, 0xe284009c},
    {0x754dc, 0xe3022fc4}, {0x754e8, 0xe28400ac}, {0x73e88, 0xe5913000}, {0x73e8c, 0xe92d4070},
    {0x73d20, 0xe5913000}, {0x73d24, 0xe92d4070}, {0x760b0, 0xe92d4ff0}, {0x760bc, 0xe5913000},
    {0x76fd8, 0xe92d43f0}, {0x76fe4, 0xe5913000}, {0x72fc4, 0xe5913000}, {0x72fc8, 0xe92d40f0},
    {0xca7ac, 0xe92d43f0}, {0xca7b0, 0xe1a06000}, {0xca7b4, 0xe590e008}, {0x50164, 0xe30d3ee4},
    {0x50168, 0xe340302e}, {0x7b5b4, 0xe3033550}, {0x7b5b8, 0xe3403039}, {0x7b5bc, 0xe5d320f1},
    {0x7c9ac, 0xe92d4030}, {0x7c9b0, 0xe3054000},
};

#elif defined(SGTAP_TARGET_S4U12K_REVB)
/* ---- Saturn 4 Ultra 12K Rev B (V1.5.4B, zhinengpai-3ds006s) ---- */
#define SG_BOARD          "12K Rev B V1.5.4B"
#define SG_HAS_HEATER     0
#define SG_HAS_CPL        1
#define SG_FSM_PROBE_OFF  0x50u           /* P + 0x4c + 4: PROBE handler ptr in heap RAM */
#define SG_FSM_LEVEL_OFF  0x60u           /* P + 0x5c + 4: LEVEL handler ptr in heap RAM */
#define SG_FSM_S1_SLOT    0x8cu           /* P + 0x8c: STAGE1 state slot for fsm_transition */
#define SG_FSM_S1_OFF     0x90u           /* P + 0x8c + 4: STAGE1 handler ptr in heap RAM */
#define SG_FSM_S2_OFF     0xa0u           /* P + 0x9c + 4: STAGE2 handler ptr in heap RAM */
#define SG_FSM_S3_OFF     0xb0u           /* P + 0xac + 4: STAGE3 handler ptr in heap RAM */
#define SG_FSM_PROBE_FN   0x73f70u
#define SG_FSM_LEVEL_FN   0x73e08u
#define SG_FSM_S1_FN      0x76198u
#define SG_FSM_S2_FN      0x770c0u
#define SG_FSM_S3_FN      0x730acu
#define SG_FSM_TRANS      0xca894u        /* void fsm_transition(void *fsm, void *state_slot) */
#define SG_AXIS_IDLE      0x50164u        /* int axis_is_idle(int axis): 0=Z, 1=Tilt */
#define SG_PO_WAC         0x244u          /* P + 0x244: Wait After Cure (float ms) */
#define SG_PO_WAL         0x248u          /* P + 0x248: Wait After Lift (float ms) */
#define SG_PO_S3_SUB      0x2f2u          /* P + 0x2f2: STAGE3 sub-state (1..5) */
#define SG_PO_S3_T0       0x308u          /* P + 0x308: STAGE3 u64 ms timestamp */
#define SG_LCD_CMD        0x7ca94u        /* int lcd_cmd(uint8_t cmd): 8 = commit frame */
#define SG_LCD_COMMIT_CMD 8u              /* 0x08 on raw-stream 12K/M5U; 0x29 on 16K */
#define SG_FAN_CTRL       0x7b69cu        /* void fan_ctrl(int mode): 2 = exposing, 1 = idle */
#define SG_GAUGE_CS1237   1               /* /dev/cs1237_device (cs1237.ko, 40 Hz, PGA 128), not /dev/ttyS1 */
#define SG_UV_PWM_FPGA    1
#define SG_SPI_RAW_STREAM 1
#define SG_STREAM_MIRX    1
#define SG_STREAM_MIRY    1
#define SG_LCD_W          11520u
#define SG_LCD_H          5120u
#define SG_LCD_MM_W       218.88
#define SG_LCD_MM_H       122.88
#define SG_RLE_MAXRUN     125u
#define SG_Z_MAX_MM       220.0
#define SG_PEEL_PEAKMIN   350.0
#define SG_FX_LEV_A       3.0
#define SG_FX_LEV_B       (-3.0)
#define SG_FX_DET_A       45.0
#define SG_FX_DET_B       2.0
#define SG_FX_LINE_MAX    25.5
#define SG_FX_LINE_MIN    4.0
#define SG_FX_RES_STD     100.0
#define SG_FX_RES_FLEX    204.7
#define SG_UISLEEP      1               /* patch_cpu.py ported to 12K Rev B */
#define SG_U_LOOP       0x18898u
#define SG_U_BACK       0x188a0u
#define SG_U_STUB       0x2b6788u
#define SG_U_PLT        0x18598u
#define SG_GP1_A        0u
#define SG_GP2_A        0u
#define SG_TILT_PORTED  1               /* fq6630 tilt driver verified for 12K Rev B */
#define SG_T_OBJS       0x2f3aa8u
#define SG_T_OPS_ROM    0x206654u
#define SG_T_MUTEX      0x396018u
#define SG_T_WREG       0x7e040u
#define SG_T_RREG       0x7e154u
#define SG_T_MOVE       0x7e6e0u
#define SG_B_QUEUE      0x2f29d0u
#define SG_B_QSEND      0xded60u
#define SG_TR_CUR       0x2f2a98u
#define SG_TR_FLAG      0x2d73c9u
#define SG_PPTR         0x2e04d8u       /* print object 0x2dffc0 + 0x518 -> print struct P */
#define SG_PSTATE       0x2f7434u       /* printer state word (10 = printing) */
#define SG_MACH         0x394550u       /* live machine settings */
#define SG_UI           0x394930u       /* live UI settings */
#define SG_UI_EMODE     0xa68u          /* UI + this: -1 = exposure ends on P+SG_PO_EXPO */
#define SG_MS_LEVEL     0x1f8u          /* machine: sg_leveing_ths (I205 E) */
#define SG_MS_FOREIGN   0x204u          /* machine: sg_foregin_triger_ths (I206 C) */
#define SG_Z_PTR        0x2eeee4u       /* axis structs [axis] */
#define SG_Z_MOVE       0x4f104u
#define SG_Z_STOP       0x4f0a0u
#define SG_Z_ARMED      0x2f2a4cu       /* CS1237 state 0x2f29fc + 0x50 */
#define SG_SAVE_MACH    0x63964u
#define SG_SAVE_UI      0x63998u
#define SG_T_PROF       0x394660u
#define SG_T_PROFPTR    0x2f2840u
#define SG_PO_HDR       0xf8
#define SG_PO_BOT       0x100
#define SG_PO_TRANS     0x104
#define SG_PO_ZT        0x210           /* target Z of the layer (float mm) */
#define SG_PO_THK       0x218           /* file general layer height (float mm) */
#define SG_PO_UV        0x238
#define SG_PO_EXPO      0x23c           /* exposure time (float ms) */
#define SG_PO_EXTRA     0x240           /* light off time */
#define SG_PO_WAIT      0x24c           /* rest time after drop (wait after retract) */
#define SG_PO_LAYER     0x29c
#define SG_PO_STATE     0x2f3
#define SG_PO_FLAG      0x2f4           /* 1 = exposing */
#define SG_PO_START     0x300           /* wait start (u64 ms) */
#define SG_PO_XSTART    0x310           /* exposure start (u64 ms) */
#define SG_RAMP         0x7b320u
#define SG_RAMP_W1      0xe3024a98u     /* movw r4, #0x2a98 (current ramp object 0x2f2a98) */
#define SG_RAMP_W3      0xe3045550u     /* movw r5, #0x4550 (machine 0x394550) */
#define SG_DSP_MUTEX    0x396000u       /* SPI transport pthread_mutex_t */
#define SG_DSP_CHAN     0x7c9e0u        /* void spi_chan(unsigned ch): 0 display, 1 motor/FPGA PWM */
#define SG_DSP_PWM      0x81914u        /* int pwm_set(int ch, int pct): ch2 fan (SoC pwm1), ch3 UV (Rev B: FPGA pwm0) */
#define SG_DSP_PWM_FREQ 0x818f4u        /* int pwm_set_freq(int ch, int hz): SoC pwm1 period in Hz */
#define SG_DSP_PWM_GET  0x81944u        /* int pwm_get(int ch) */
#define SG_PWM_UV_CH    3
#define SG_PWM_FAN_CH   2
#define SG_MS_FAN_FREQ  0xccu           /* machine: fan PWM frequency Hz (stock 200) */
#define SG_MS_FAN_PWM   0xe0u           /* machine: fan PWM duty 0..255 (read by fan_ctrl) */
#define SG_UV_TEMP      0x2f3bbcu       /* float UV LED temp degC (0x2f3ab0 + 0x10c) */
#define SG_MX_UVON      0x7b724u        /* void uv_ctrl(int mode, int pwm): (2, u8 P+0x238) on, (1, 0) off */

static const struct { uint32_t a, w; } fan_sig_target[] = {
    {0x818f4, 0xe3510000}, {0x818f8, 0xda000003}, {0x818fc, 0xe30733fc},
    {0x81914, 0xe3510000}, {0x81918, 0xba000003}, {0x8191c, 0xe30733fc},
    {0x81944, 0xe30733fc}, {0x81948, 0xe340302d}, {0x8194c, 0xe7930180},
    {0x83348, 0xe3033ab0}, {0x8334c, 0xe340302f}, {0x83354, 0xed938a43},
    {0x7b6ec, 0xedd37a38}, {0x7b6f0, 0xe3a00002}, {0x7b710, 0xea00187f},
};

static const struct { uint32_t a, w; } dsp_sig_target[] = {
    {0x7c9e0, 0xe92d4070}, {0x7c9e4, 0xe30351f0}, {0x7c9e8, 0xe340502f},
    {0x7ca94, 0xe92d4030}, {0x7ca98, 0xe3064000}, {0x7caa0, 0xe3404039},
    {0x81914, 0xe3510000}, {0x81918, 0xba000003}, {0x8191c, 0xe30733fc},
    {0x81944, 0xe30733fc}, {0x81948, 0xe340302d}, {0x8194c, 0xe7930180},
    {0x7b724, 0xe3500001}, {0x7b728, 0x9a00000a}, {0x7b72c, 0xe3500002},
    {0x777f4, 0xedd47a8e}, {0x777f8, 0xe3a00002}, {0x77808, 0xeb000fc5},
};

static const struct { uint32_t a, w; } e_sig_target[] = {
    {0x7714c, 0xe3045930}, {0x77150, 0xe3405039}, {0x77154, 0xe5953a68}, {0x77158, 0xe3730001}, {0x7715c, 0x0a00004b},
    {0x77290, 0xeb014938}, {0x77294, 0xe2843e31}, {0x77298, 0xe1c320d0}, {0x7729c, 0xe0500002}, {0x772a0, 0xe0c11003},
    {0x772a4, 0xebfe833c}, {0x772a8, 0xedd47a8f}, {0x772ac, 0xee070a10}, {0x772b0, 0xeeb47ae7}, {0x772b4, 0xeef1fa10},
    {0x772b8, 0xdaffff91},
};
static const struct { uint32_t a, w; } zl_sig_target[] = {
    {0x73738, 0xedd47a8b}, {0x7373c, 0xed940a82}, {0x73744, 0xedd40a8a}, {0x73764, 0xe3a01000}, {0x7376c, 0xebff6e64},
    {0x7676c, 0xedd60a2b}, {0x7678c, 0xed940a84}, {0x76790, 0xebff625b},
};
static const struct { uint32_t a, w; } w_sig_target[] = {
    {0x76998, 0xeb014b76}, {0x7699c, 0xe3a03002}, {0x769a0, 0xe5c432f3}, {0x769a4, 0xe5840300}, {0x769a8, 0xe5841304},
    {0x77134, 0xe5d432f3}, {0x77138, 0xe3530002}, {0x7713c, 0x0a0000f1}, {0x77508, 0xe3043550}, {0x7750c, 0xe3403039},
    {0x77510, 0xed9f7a11}, {0x77514, 0xedd37a62}, {0x77518, 0xeef47ac7}, {0x7751c, 0xeef1fa10}, {0x77560, 0xed948a93},
    {0x77564, 0xeb014883}, {0x77568, 0xe2843c03}, {0x7756c, 0xe1c320d0}, {0x77570, 0xe0500002}, {0x77574, 0xe0c11003},
    {0x77578, 0xebfe8287}, {0x7757c, 0xedd47a90}, {0x77580, 0xee787a27}, {0x77584, 0xee070a10}, {0x77588, 0xeeb47ae7},
    {0x731a4, 0xe59420f8}, {0x731a8, 0xe594329c}, {0x731ac, 0xe2822a01}, {0x731b0, 0xe2833001}, {0x731b4, 0xe5922010},
    {0x731b8, 0xe1530002},
};
static const struct { uint32_t a, w; } h_sig_target[] = {
    {0x4f104, 0xe92d43f0}, {0x4f108, 0xe30e4ee4}, {0x4f10c, 0xe340402e}, {0x4f110, 0xeef70ac0}, {0x4f0a0, 0xe30e3ee4},
    {0x4f0a4, 0xe340302e}, {0x4f0a8, 0xe92d4070}, {0x4f0ac, 0xe1a06000}, {0x63964, 0xe92d4070}, {0x63968, 0xe3024404},
    {0x63978, 0xe3000074}, {0x6397c, 0xe3400034}, {0x63980, 0xebfffa8c}, {0x63994, 0xe8bd8070}, {0x63998, 0xe92d4070},
    {0x6399c, 0xe3024404}, {0x639ac, 0xe30f0870}, {0x639b0, 0xe3400033}, {0x639b4, 0xebfffed0}, {0x639c8, 0xe8bd8070},
    {0xb4484, 0xe3073430}, {0xb4488, 0xe340302f}, {0xb448c, 0xe5930004}, {0xb4490, 0xe12fff1e},
    {0x7ab68, 0xe5845054}, {0x7ab6c, 0xe5843050},
};
static const struct { uint32_t a, w; } t_sig_target[] = {
    {0x7e6e0, 0xe92d41f0}, {0x7e6e4, 0xe3045550}, {0x7e6f4, 0xe3060018}, {0x7e6f8, 0xe3400039},
    {0x7e7c8, 0xe3a01021}, {0x7e7d0, 0xebfffe5f}, {0x7e7d8, 0xe3a0102d}, {0x7e7e0, 0xe0882002},
    {0x7e7e4, 0xebfffe15}, {0x7e7f0, 0xe3a01027}, {0x7e7f4, 0xebfffe11}, {0x7e7f8, 0xe3570000},
    {0x7e800, 0xe3a0102c}, {0x7e81c, 0xe3060018}, {0x7e820, 0xe3400039}, {0x7e830, 0xe3012999},
    {0x7e834, 0xe3a0102c}, {0x7e83c, 0xebfffdff}, {0x7e040, 0xe92d4ff0}, {0x7e044, 0xe24dd02c},
    {0x7e048, 0xe6ef3072}, {0x7e04c, 0xe1a0bc22}, {0x7e050, 0xe3818080}, {0x7e154, 0xe92d4ff0},
    {0x7e158, 0xe24dd06c}, {0x7e15c, 0xe1a09001}, {0x7e160, 0xe1a0b002}, {0x7e164, 0xe58d203c},
    {0x7e20c, 0xe359006f}, {0x7e210, 0x13590035}, {0x7e214, 0xe2492021}, {0x7e218, 0x03a03001},
    {0x7e21c, 0x13a03000}, {0x7e220, 0xe3520001}, {0x7e224, 0x93833001}, {0x7e228, 0xe153000a},
    {0x7e22c, 0x1a000049}, {0x82fc0, 0xe1853006}, {0x82fc4, 0xe3570001}, {0x82fc8, 0x03530000},
    {0x82fcc, 0x0a000009}, {0x82fd0, 0xe598c018}, {0x82fd4, 0xe1a03007}, {0x82fd8, 0xe1a02006},
    {0x82fdc, 0xe1a01005}, {0x82fe0, 0xe1a00004}, {0x82fe4, 0xe59ce00c}, {0x82fe8, 0xe1a0c00e},
    {0x82fec, 0xe28dd010}, {0x82ff0, 0xe8bd41f0}, {0x82ff4, 0xe12fff1c}, {0x206654, 0x0007e3b8},
    {0x206658, 0x00000000}, {0x20665c, 0x0007e6a0}, {0x206660, 0x0007e6e0}, {0x206664, 0x0007e884},
    {0x206668, 0x0007e8e4}, {0x20666c, 0x0007e9c4}, {0x206670, 0x0007e9fc}, {0x206674, 0x0007e9f4},
    {0x206678, 0x00000000}, {0x20667c, 0x00000000}, {0x206680, 0x0007e940}, {0x206684, 0x0007e844},
    {0x206688, 0x0007eac4}, {0x20668c, 0x0007ebb0},
};
static const struct { uint32_t a, w; } tp_sig_target[] = {
    {0x76fe4, 0xe59f2024}, {0x76fe8, 0xe3023840}, {0x76fec, 0xe340302f}, {0x76ff0, 0xe5832000},
    {0x77010, 0x00394660}, {0x77014, 0x00394698}, {0x7346c, 0xe3027840}, {0x73470, 0xe340702f},
    {0x7347c, 0xe597c000}, {0x6111c, 0xedd44a44}, {0x611c8, 0xe5946144}, {0x7a494, 0xe3043550},
    {0x7a498, 0xe3403039}, {0x7a49c, 0xe593c0ec}, {0x7a4b8, 0xe5dee012}, {0x7a4d0, 0xe30239d0},
    {0x7a4ec, 0xe5930000}, {0x7a4fc, 0xeb019217},
};
static const struct { uint32_t a, w; } tr_sig_target[] = {
    {0x7b324, 0xe3024a98}, {0x7b328, 0xe340402f}, {0x7b32c, 0xe3045550}, {0x7b330, 0xe3405039},
    {0x7b334, 0xe5d42000}, {0x7b338, 0xe5d41001}, {0x7b344, 0xe5d52102}, {0x7b350, 0xe5d43000},
    {0x7b354, 0xe5d52101}, {0x7b35c, 0x030733c8}, {0x7b360, 0x0340302d},
};
static const struct { uint32_t a, w; } cpl_sig_target[] = {
    {0x7558c, 0xe3062198}, {0x75598, 0xe284008c}, {0x755a8, 0xe30720c0}, {0x755b4, 0xe284009c},
    {0x755c4, 0xe30320ac}, {0x755d0, 0xe28400ac}, {0x73f70, 0xe5913000}, {0x73f74, 0xe92d4070},
    {0x73e08, 0xe5913000}, {0x73e0c, 0xe92d4070}, {0x76198, 0xe92d4ff0}, {0x761a4, 0xe5913000},
    {0x770c0, 0xe92d43f0}, {0x770cc, 0xe5913000}, {0x730ac, 0xe5913000}, {0x730b0, 0xe92d40f0},
    {0xca894, 0xe92d43f0}, {0xca898, 0xe1a06000}, {0xca89c, 0xe590e008},
    {0x50164, 0xe30e3ee4}, {0x50168, 0xe340302e},
    {0x7b69c, 0xe3043550}, {0x7b6a0, 0xe3403039}, {0x7b6a4, 0xe5d320f1},
};

#elif defined(SGTAP_TARGET_S4U12K_REVA)
/* ---- Saturn 4 Ultra 12K Rev A (V1.5.3, zhinengpai-3ds006) ---- */
#define SG_BOARD          "12K Rev A V1.5.3"
#define SG_HAS_HEATER     0
#define SG_HAS_CPL        1
#define SG_FSM_PROBE_OFF  0x50u           /* P + 0x4c + 4: PROBE handler ptr in heap RAM */
#define SG_FSM_LEVEL_OFF  0x60u           /* P + 0x5c + 4: LEVEL handler ptr in heap RAM */
#define SG_FSM_S1_SLOT    0x8cu           /* P + 0x8c: STAGE1 state slot for fsm_transition */
#define SG_FSM_S1_OFF     0x90u           /* P + 0x8c + 4: STAGE1 handler ptr in heap RAM */
#define SG_FSM_S2_OFF     0xa0u           /* P + 0x9c + 4: STAGE2 handler ptr in heap RAM */
#define SG_FSM_S3_OFF     0xb0u           /* P + 0xac + 4: STAGE3 handler ptr in heap RAM */
#define SG_FSM_PROBE_FN   0x73e88u
#define SG_FSM_LEVEL_FN   0x73d20u
#define SG_FSM_S1_FN      0x760b0u
#define SG_FSM_S2_FN      0x76fd8u
#define SG_FSM_S3_FN      0x72fc4u
#define SG_FSM_TRANS      0xca7acu        /* void fsm_transition(void *fsm, void *state_slot) */
#define SG_AXIS_IDLE      0x50164u        /* int axis_is_idle(int axis): 0=Z, 1=Tilt */
#define SG_PO_WAC         0x244u          /* P + 0x244: Wait After Cure (float ms) */
#define SG_PO_WAL         0x248u          /* P + 0x248: Wait After Lift (float ms) */
#define SG_PO_S3_SUB      0x2f2u          /* P + 0x2f2: STAGE3 sub-state (1..5) */
#define SG_PO_S3_T0       0x308u          /* P + 0x308: STAGE3 u64 ms timestamp */
#define SG_LCD_CMD        0x7c9acu        /* int lcd_cmd(uint8_t cmd): 8 = commit frame */
#define SG_LCD_COMMIT_CMD 8u              /* 0x08 on raw-stream 12K/M5U */
#define SG_FAN_CTRL       0x7b5b4u        /* void fan_ctrl(int mode): 2 = exposing, 1 = idle */
#define SG_GAUGE_CS1237   1               /* /dev/cs1237_device (cs1237.ko, 40 Hz, PGA 128), not /dev/ttyS1 */
#define SG_UV_PWM_FPGA    0
#define SG_SPI_RAW_STREAM 1
#define SG_STREAM_MIRX    1
#define SG_STREAM_MIRY    1
#define SG_LCD_W          11520u
#define SG_LCD_H          5120u
#define SG_LCD_MM_W       218.88
#define SG_LCD_MM_H       122.88
#define SG_RLE_MAXRUN     125u
#define SG_Z_MAX_MM       220.0
#define SG_PEEL_PEAKMIN   350.0
#define SG_FX_LEV_A       3.0
#define SG_FX_LEV_B       (-3.0)
#define SG_FX_DET_A       45.0
#define SG_FX_DET_B       2.0
#define SG_FX_LINE_MAX    25.5
#define SG_FX_LINE_MIN    4.0
#define SG_FX_RES_STD     100.0
#define SG_FX_RES_FLEX    204.7
#define SG_UISLEEP      1               /* patch_cpu.py ported to 12K Rev A */
#define SG_U_LOOP       0x18894u
#define SG_U_BACK       0x1889cu
#define SG_U_STUB       0x2b6638u
#define SG_U_PLT        0x18598u
#define SG_GP1_A        0u
#define SG_GP2_A        0u
#define SG_TILT_PORTED  1               /* fq6630 tilt driver verified for 12K Rev A */
#define SG_T_OBJS       0x2f2aa8u
#define SG_T_OPS_ROM    0x20656cu
#define SG_T_MUTEX      0x395018u
#define SG_T_WREG       0x7df58u
#define SG_T_RREG       0x7e06cu
#define SG_T_MOVE       0x7e5f8u
#define SG_B_QUEUE      0x2f19d0u
#define SG_B_QSEND      0xdec78u
#define SG_TR_CUR       0x2f1a98u
#define SG_TR_FLAG      0x2d63c9u
#define SG_PPTR         0x2df4d8u       /* print object 0x2defc0 + 0x518 -> print struct P */
#define SG_PSTATE       0x2f6434u
#define SG_MACH         0x393550u
#define SG_UI           0x393930u
#define SG_UI_EMODE     0xa68u
#define SG_MS_LEVEL     0x1f8u
#define SG_MS_FOREIGN   0x204u
#define SG_Z_PTR        0x2edee4u
#define SG_Z_MOVE       0x4f104u
#define SG_Z_STOP       0x4f0a0u
#define SG_Z_ARMED      0x2f1a4cu       /* CS1237 state 0x2f19fc + 0x50 */
#define SG_SAVE_MACH    0x6387cu
#define SG_SAVE_UI      0x638b0u
#define SG_T_PROF       0x393660u
#define SG_T_PROFPTR    0x2f1840u
#define SG_PO_HDR       0xf8
#define SG_PO_BOT       0x100
#define SG_PO_TRANS     0x104
#define SG_PO_ZT        0x210
#define SG_PO_THK       0x218
#define SG_PO_UV        0x238
#define SG_PO_EXPO      0x23c
#define SG_PO_EXTRA     0x240
#define SG_PO_WAIT      0x24c
#define SG_PO_LAYER     0x29c
#define SG_PO_STATE     0x2f3
#define SG_PO_FLAG      0x2f4
#define SG_PO_START     0x300
#define SG_PO_XSTART    0x310
#define SG_RAMP         0x7b238u
#define SG_RAMP_W1      0xe3014a98u     /* movw r4, #0x1a98 (current ramp object 0x2f1a98) */
#define SG_RAMP_W3      0xe3035550u     /* movw r5, #0x3550 (machine 0x393550) */
#define SG_DSP_MUTEX    0x395000u       /* SPI transport pthread_mutex_t */
#define SG_DSP_CHAN     0x7c8f8u        /* void spi_chan(unsigned ch): 0 display, 1 motor/FPGA PWM */
#define SG_DSP_PWM      0x8182cu        /* int pwm_set(int ch, int pct): ch2 fan (SoC pwm1), ch3 UV (Rev A: SoC pwm0) */
#define SG_DSP_PWM_FREQ 0x8180cu        /* int pwm_set_freq(int ch, int hz): SoC pwm1 period in Hz */
#define SG_DSP_PWM_GET  0x8185cu        /* int pwm_get(int ch) */
#define SG_PWM_UV_CH    3
#define SG_PWM_FAN_CH   2
#define SG_MS_FAN_FREQ  0xccu           /* machine: fan PWM frequency Hz (stock 200) */
#define SG_MS_FAN_PWM   0xe0u           /* machine: fan PWM duty 0..255 (read by fan_ctrl) */
#define SG_UV_TEMP      0x2f2bbcu       /* float UV LED temp degC (0x2f2ab0 + 0x10c) */
#define SG_MX_UVON      0x7b63cu        /* void uv_ctrl(int mode, int pwm): (2, u8 P+0x238) on, (1, 0) off */

static const struct { uint32_t a, w; } fan_sig_target[] = {
    {0x8180c, 0xe3510000}, {0x81810, 0xda000003}, {0x81814, 0xe30633fc},
    {0x8182c, 0xe3510000}, {0x81830, 0xba000003}, {0x81834, 0xe30633fc},
    {0x8185c, 0xe30633fc}, {0x81860, 0xe340302d}, {0x81864, 0xe7930180},
    {0x83260, 0xe3023ab0}, {0x83264, 0xe340302f}, {0x8326c, 0xed938a43},
    {0x7b604, 0xedd37a38}, {0x7b608, 0xe3a00002}, {0x7b628, 0xea00187f},
};

static const struct { uint32_t a, w; } dsp_sig_target[] = {
    {0x7c8f8, 0xe92d4070}, {0x7c8fc, 0xe30251f0}, {0x7c900, 0xe340502f},
    {0x7c9ac, 0xe92d4030}, {0x7c9b0, 0xe3054000}, {0x7c9b8, 0xe3404039},
    {0x8182c, 0xe3510000}, {0x81830, 0xba000003}, {0x81834, 0xe30633fc},
    {0x8185c, 0xe30633fc}, {0x81860, 0xe340302d}, {0x81864, 0xe7930180},
    {0x7b63c, 0xe3500001}, {0x7b640, 0x9a00000a}, {0x7b644, 0xe3500002},
    {0x7770c, 0xedd47a8e}, {0x77710, 0xe3a00002}, {0x77720, 0xeb000fc5},
};

static const struct { uint32_t a, w; } e_sig_target[] = {
    {0x77064, 0xe3035930}, {0x77068, 0xe3405039}, {0x7706c, 0xe5953a68}, {0x77070, 0xe3730001}, {0x77074, 0x0a00004b},
    {0x771a8, 0xeb014938}, {0x771ac, 0xe2843e31}, {0x771b0, 0xe1c320d0}, {0x771b4, 0xe0500002}, {0x771b8, 0xe0c11003},
    {0x771bc, 0xebfe8376}, {0x771c0, 0xedd47a8f}, {0x771c4, 0xee070a10}, {0x771c8, 0xeeb47ae7}, {0x771cc, 0xeef1fa10},
    {0x771d0, 0xdaffff91},
};
static const struct { uint32_t a, w; } zl_sig_target[] = {
    {0x73650, 0xedd47a8b}, {0x73654, 0xed940a82}, {0x7365c, 0xedd40a8a}, {0x7367c, 0xe3a01000}, {0x73684, 0xebff6e9e},
    {0x76684, 0xedd60a2b}, {0x766a4, 0xed940a84}, {0x766a8, 0xebff6295},
};
static const struct { uint32_t a, w; } w_sig_target[] = {
    {0x768b0, 0xeb014b76}, {0x768b4, 0xe3a03002}, {0x768b8, 0xe5c432f3}, {0x768bc, 0xe5840300}, {0x768c0, 0xe5841304},
    {0x7704c, 0xe5d432f3}, {0x77050, 0xe3530002}, {0x77054, 0x0a0000f1}, {0x77420, 0xe3033550}, {0x77424, 0xe3403039},
    {0x77428, 0xed9f7a11}, {0x7742c, 0xedd37a62}, {0x77430, 0xeef47ac7}, {0x77434, 0xeef1fa10}, {0x77478, 0xed948a93},
    {0x7747c, 0xeb014883}, {0x77480, 0xe2843c03}, {0x77484, 0xe1c320d0}, {0x77488, 0xe0500002}, {0x7748c, 0xe0c11003},
    {0x77490, 0xebfe82c1}, {0x77494, 0xedd47a90}, {0x77498, 0xee787a27}, {0x7749c, 0xee070a10}, {0x774a0, 0xeeb47ae7},
    {0x730bc, 0xe59420f8}, {0x730c0, 0xe594329c}, {0x730c4, 0xe2822a01}, {0x730c8, 0xe2833001}, {0x730cc, 0xe5922010},
    {0x730d0, 0xe1530002},
};
static const struct { uint32_t a, w; } h_sig_target[] = {
    {0x4f104, 0xe92d43f0}, {0x4f108, 0xe30d4ee4}, {0x4f10c, 0xe340402e}, {0x4f110, 0xeef70ac0}, {0x4f0a0, 0xe30d3ee4},
    {0x4f0a4, 0xe340302e}, {0x4f0a8, 0xe92d4070}, {0x4f0ac, 0xe1a06000}, {0x6387c, 0xe92d4070}, {0x63880, 0xe3014404},
    {0x63890, 0xe30f0074}, {0x63894, 0xe3400033}, {0x63898, 0xebfffa8c}, {0x638ac, 0xe8bd8070}, {0x638b0, 0xe92d4070},
    {0x638b4, 0xe3014404}, {0x638c4, 0xe30e0870}, {0x638c8, 0xe3400033}, {0x638cc, 0xebfffed0}, {0x638e0, 0xe8bd8070},
    {0xb439c, 0xe3063430}, {0xb43a0, 0xe340302f}, {0xb43a4, 0xe5930004}, {0xb43a8, 0xe12fff1e},
    {0x7aa80, 0xe5845054}, {0x7aa84, 0xe5843050},
};
static const struct { uint32_t a, w; } t_sig_target[] = {
    {0x7e5f8, 0xe92d41f0}, {0x7e5fc, 0xe3035550}, {0x7e60c, 0xe3050018}, {0x7e610, 0xe3400039},
    {0x7e6e0, 0xe3a01021}, {0x7e6e8, 0xebfffe5f}, {0x7e6f0, 0xe3a0102d}, {0x7e6f8, 0xe0882002},
    {0x7e6fc, 0xebfffe15}, {0x7e708, 0xe3a01027}, {0x7e70c, 0xebfffe11}, {0x7e710, 0xe3570000},
    {0x7e718, 0xe3a0102c}, {0x7e734, 0xe3050018}, {0x7e738, 0xe3400039}, {0x7e748, 0xe3012999},
    {0x7e74c, 0xe3a0102c}, {0x7e754, 0xebfffdff}, {0x7df58, 0xe92d4ff0}, {0x7df5c, 0xe24dd02c},
    {0x7df60, 0xe6ef3072}, {0x7df64, 0xe1a0bc22}, {0x7df68, 0xe3818080}, {0x7e06c, 0xe92d4ff0},
    {0x7e070, 0xe24dd06c}, {0x7e074, 0xe1a09001}, {0x7e078, 0xe1a0b002}, {0x7e07c, 0xe58d203c},
    {0x7e124, 0xe359006f}, {0x7e128, 0x13590035}, {0x7e12c, 0xe2492021}, {0x7e130, 0x03a03001},
    {0x7e134, 0x13a03000}, {0x7e138, 0xe3520001}, {0x7e13c, 0x93833001}, {0x7e140, 0xe153000a},
    {0x7e144, 0x1a000049}, {0x82ed8, 0xe1853006}, {0x82edc, 0xe3570001}, {0x82ee0, 0x03530000},
    {0x82ee4, 0x0a000009}, {0x82ee8, 0xe598c018}, {0x82eec, 0xe1a03007}, {0x82ef0, 0xe1a02006},
    {0x82ef4, 0xe1a01005}, {0x82ef8, 0xe1a00004}, {0x82efc, 0xe59ce00c}, {0x82f00, 0xe1a0c00e},
    {0x82f04, 0xe28dd010}, {0x82f08, 0xe8bd41f0}, {0x82f0c, 0xe12fff1c}, {0x20656c, 0x0007e2d0},
    {0x206570, 0x00000000}, {0x206574, 0x0007e5b8}, {0x206578, 0x0007e5f8}, {0x20657c, 0x0007e79c},
    {0x206580, 0x0007e7fc}, {0x206584, 0x0007e8dc}, {0x206588, 0x0007e914}, {0x20658c, 0x0007e90c},
    {0x206590, 0x00000000}, {0x206594, 0x00000000}, {0x206598, 0x0007e858}, {0x20659c, 0x0007e75c},
    {0x2065a0, 0x0007e9dc}, {0x2065a4, 0x0007eac8},
};
static const struct { uint32_t a, w; } tp_sig_target[] = {
    {0x76efc, 0xe59f2024}, {0x76f00, 0xe3013840}, {0x76f04, 0xe340302f}, {0x76f08, 0xe5832000},
    {0x76f28, 0x00393660}, {0x76f2c, 0x00393698}, {0x73384, 0xe3017840}, {0x73388, 0xe340702f},
    {0x73394, 0xe597c000}, {0x61034, 0xedd44a44}, {0x610e0, 0xe5946144}, {0x7a3ac, 0xe3033550},
    {0x7a3b0, 0xe3403039}, {0x7a3b4, 0xe593c0ec}, {0x7a3d0, 0xe5dee012}, {0x7a3e8, 0xe30139d0},
    {0x7a404, 0xe5930000}, {0x7a414, 0xeb019217},
};
static const struct { uint32_t a, w; } tr_sig_target[] = {
    {0x7b23c, 0xe3014a98}, {0x7b240, 0xe340402f}, {0x7b244, 0xe3035550}, {0x7b248, 0xe3405039},
    {0x7b24c, 0xe5d42000}, {0x7b250, 0xe5d41001}, {0x7b25c, 0xe5d52102}, {0x7b268, 0xe5d43000},
    {0x7b26c, 0xe5d52101}, {0x7b274, 0x030633c8}, {0x7b278, 0x0340302d},
};
static const struct { uint32_t a, w; } cpl_sig_target[] = {
    {0x754a4, 0xe30620b0}, {0x754b0, 0xe284008c}, {0x754c0, 0xe3062fd8}, {0x754cc, 0xe284009c},
    {0x754dc, 0xe3022fc4}, {0x754e8, 0xe28400ac}, {0x73e88, 0xe5913000}, {0x73e8c, 0xe92d4070},
    {0x73d20, 0xe5913000}, {0x73d24, 0xe92d4070}, {0x760b0, 0xe92d4ff0}, {0x760bc, 0xe5913000},
    {0x76fd8, 0xe92d43f0}, {0x76fe4, 0xe5913000}, {0x72fc4, 0xe5913000}, {0x72fc8, 0xe92d40f0},
    {0xca7ac, 0xe92d43f0}, {0xca7b0, 0xe1a06000}, {0xca7b4, 0xe590e008}, {0x50164, 0xe30d3ee4},
    {0x50168, 0xe340302e}, {0x7b5b4, 0xe3033550}, {0x7b5b8, 0xe3403039}, {0x7b5bc, 0xe5d320f1},
    {0x7c9ac, 0xe92d4030}, {0x7c9b0, 0xe3054000},
};

#elif defined(SGTAP_TARGET_S4U16K_REVB)
/* ---- Saturn 4 Ultra 16K Rev B (V1.5.7B, zhinengpai-3dbs009s) ---- */
#define SG_BOARD          "16K Rev B V1.5.7B"
#define SG_HAS_HEATER     1
#define SG_HAS_CPL        1
#define SG_FSM_PROBE_OFF  0x50u           /* P + 0x4c + 4: PROBE handler ptr in heap RAM */
#define SG_FSM_LEVEL_OFF  0x60u           /* P + 0x5c + 4: LEVEL handler ptr in heap RAM */
#define SG_FSM_S1_SLOT    0x8cu           /* P + 0x8c: STAGE1 state slot for fsm_transition */
#define SG_FSM_S1_OFF     0x90u           /* P + 0x8c + 4: STAGE1 handler ptr in heap RAM */
#define SG_FSM_S2_OFF     0xa0u           /* P + 0x9c + 4: STAGE2 handler ptr in heap RAM */
#define SG_FSM_S3_OFF     0xb0u           /* P + 0xac + 4: STAGE3 handler ptr in heap RAM */
#define SG_FSM_PROBE_FN   0x78fb0u
#define SG_FSM_LEVEL_FN   0x78c2cu
#define SG_FSM_S1_FN      0x7bc98u
#define SG_FSM_S2_FN      0x7d0e4u
#define SG_FSM_S3_FN      0x79eb0u
#define SG_FSM_TRANS      0xd3ffcu        /* void fsm_transition(void *fsm, void *state_slot) */
#define SG_AXIS_IDLE      0x546b4u        /* int axis_is_idle(int axis): 0=Z, 1=Tilt */
#define SG_PO_WAC         0x254u          /* P + 0x254: Wait After Cure (float ms) */
#define SG_PO_WAL         0x258u          /* P + 0x258: Wait After Lift (float ms) */
#define SG_PO_S3_SUB      0x30au          /* P + 0x30a: STAGE3 sub-state (1..5) */
#define SG_PO_S3_T0       0x320u          /* P + 0x320: STAGE3 u64 ms timestamp */
#define SG_LCD_CMD        0x833e8u        /* int lcd_commit(void): sends {0x29,0,0,0} */
#define SG_LCD_COMMIT_CMD 0x29u           /* unused on 16K (hardcoded inside SG_LCD_CMD) */
#define SG_FAN_CTRL       0x81c94u        /* void fan_ctrl(int mode): 2 = exposing, 1 = idle */
#define SG_H_DEV          0x2fed38u
#define SG_H_SETSTATE     0x8ac10u
#define SG_MACH_TANK_RANGE2 0x1acu /* int32 C, lower restart delta */
static const struct { uint32_t a, w; } heat_range_sig_target[] = {
    {0x8a384, 0xe59821ac}, {0x8a388, 0xe0433002}, {0x8a394, 0xeeb47ae7},
};
#define SG_GAUGE_CS1237   0               /* UART /dev/ttyS1 strain gauge board (~5 Hz) */
#define SG_UV_PWM_FPGA    1
#define SG_SPI_RAW_STREAM 0
#define SG_STREAM_MIRX    1
#define SG_STREAM_MIRY    1
#define SG_LCD_W          15120u
#define SG_LCD_H          6230u
#define SG_LCD_MM_W       211.68
#define SG_LCD_MM_H       118.37
#define SG_RLE_MAXRUN     72u
#define SG_Z_MAX_MM       220.0
#define SG_PEEL_PEAKMIN   100.0
#define SG_FX_LEV_A       3.0
#define SG_FX_LEV_B       (-3.0)
#define SG_FX_DET_A       45.0
#define SG_FX_DET_B       3.0
#define SG_FX_LINE_MAX    32.0
#define SG_FX_LINE_MIN    8.0
#define SG_FX_RES_STD     100.0
#define SG_FX_RES_FLEX    204.7
#define SG_UISLEEP      1
#define SG_U_LOOP       0x188b0u
#define SG_U_BACK       0x188b8u
#define SG_U_STUB       0x2c164cu
#define SG_U_PLT        0x18598u
#define SG_GP1_A        0x7ea60u
#define SG_GP2_A        0x7eb4cu
#define SG_TILT_PORTED  1
#define SG_T_OBJS       0x2fed30u
#define SG_T_OPS_ROM    0x210238u
#define SG_T_MUTEX      0x3a15a8u
#define SG_T_WREG       0x84c00u
#define SG_T_RREG       0x84d14u
#define SG_T_MOVE       0x852a8u
#define SG_B_QUEUE      0x2fdc28u
#define SG_B_QSEND      0xe881cu
#define SG_TR_CUR       0x2fdd00u
#define SG_TR_FLAG      0x2e1681u
#define SG_PPTR         0x2eb6d8u
#define SG_PSTATE       0x30280cu
#define SG_MACH         0x39fa30u
#define SG_UI           0x39fe78u
#define SG_UI_EMODE     0xa70u
#define SG_MS_LEVEL     0x224u
#define SG_MS_FOREIGN   0x230u
#define SG_Z_PTR        0x2fa124u
#define SG_Z_MOVE       0x5361cu
#define SG_Z_STOP       0x535b8u
#define SG_Z_ARMED      0x2fdcb4u
#define SG_SAVE_MACH    0x68824u
#define SG_SAVE_UI      0x68858u
#define SG_T_PROF       0x39fb40u
#define SG_T_PROFPTR    0x2fda90u
#define SG_PO_HDR       0x108
#define SG_PO_BOT       0x110
#define SG_PO_TRANS     0x114
#define SG_PO_ZT        0x220
#define SG_PO_THK       0x228
#define SG_PO_UV        0x248
#define SG_PO_EXPO      0x24c
#define SG_PO_EXTRA     0x250
#define SG_PO_WAIT      0x25c
#define SG_PO_LAYER     0x2ac
#define SG_PO_STATE     0x30b
#define SG_PO_FLAG      0x30c
#define SG_PO_START     0x318
#define SG_PO_XSTART    0x338
#define SG_RAMP         0x81908u
#define SG_RAMP_W1      0xe30d4d00u
#define SG_RAMP_W3      0xe30f5a30u
#define SG_DSP_MUTEX    0x3a1590u       /* SPI transport pthread_mutex_t */
#define SG_DSP_CHAN     0x831dcu        /* void spi_chan(unsigned ch): 0 display, 1 fan */
#define SG_DSP_PWM      0x884d8u        /* int pwm_set(int ch, int pct): ch0 UV (Rev B: FPGA pwm0), ch3 fan (link ch1) */
#define SG_DSP_PWM_FREQ 0u              /* 16K fan is FPGA SPI PWM (fixed period) */
#define SG_DSP_PWM_GET  0x88508u        /* int pwm_get(int ch) */
#define SG_PWM_UV_CH    0
#define SG_PWM_FAN_CH   3
#define SG_MS_FAN_FREQ  0xccu
#define SG_MS_FAN_PWM   0xe0u           /* machine: fan PWM duty 0..255 (read by fan_ctrl) */
#define SG_UV_TEMP      0x2fef84u       /* float UV LED temp degC (0x2fee78 + 0x10c) */
#define SG_MX_UVON      0x81d14u        /* void uv_ctrl(int mode, int pwm): (2, u8 P+0x248) on, (1, 0) off */

static const struct { uint32_t a, w; } fan_sig_target[] = {
    {0x884d8, 0xe3510000}, {0x884dc, 0xba000003}, {0x884e0, 0xe30136b0}, {0x88508, 0xe30136b0},
    {0x8850c, 0xe340302e}, {0x88510, 0xe7930180}, {0x8af48, 0xe30e3e78}, {0x8af4c, 0xe340302f},
    {0x8af54, 0xed938a43}, {0x81ce4, 0xedd37a38}, {0x81ce8, 0xe3a00003}, {0x81d08, 0xea0019f2},
};

static const struct { uint32_t a, w; } dsp_sig_target[] = {
    {0x831dc, 0xe92d4070}, {0x831e0, 0xe30e5458}, {0x831e4, 0xe340502f}, {0x884d8, 0xe3510000},
    {0x884dc, 0xba000003}, {0x884e0, 0xe30136b0}, {0x81d14, 0xe3500001}, {0x81d18, 0x9a00000a},
    {0x81d1c, 0xe3500002},
};

static const struct { uint32_t a, w; } h_sig_target[] = {
    {0x4dcc0, 0xe92d4010}, {0x4dcc4, 0xeb01bfc7}, {0x4dcc8, 0xe30f3a30}, {0x4dccc, 0xe3403039},
    {0x4dcd0, 0xe350000a}, {0x4dcd4, 0x05930198}, {0x4dcd8, 0x159301a0}, {0x4dcdc, 0xe8bd8010},
    {0x68824, 0xe92d4070}, {0x68828, 0xe30d464c}, {0x68838, 0xe30b0554}, {0x6883c, 0xe3400034},
    {0x68840, 0xebfff941}, {0x68854, 0xe8bd8070}, {0x68858, 0xe92d4070}, {0x6885c, 0xe30d464c},
    {0x6886c, 0xe30a0d50}, {0x68870, 0xe3400034}, {0x68874, 0xebfffdb9}, {0x68888, 0xe8bd8070},
    {0x8ac00, 0xe30e3d38}, {0x8ac04, 0xe340302f}, {0x8ac08, 0xe5930114}, {0x8ac10, 0xe30e3d38},
    {0x8ac14, 0xe340302f}, {0x8ac18, 0xe5830114}, {0x8ac1c, 0xe3a00000}, {0xbdbe8, 0xe3023808},
    {0xbdbec, 0xe3403030}, {0xbdbf0, 0xe5930004}, {0x6529c, 0xe5d51014}, {0x652b8, 0xe5c41004},
    {0x65688, 0xe2841f65}, {0x48b0c, 0xe5d46015}, {0x48b28, 0xe5c43015}, {0x48b50, 0xe5d32014},
    {0x48b58, 0xe5c32014}, {0x4caf8, 0xe5d33015}, {0x4cb44, 0xe5d33014}, {0x5361c, 0xe92d43f0},
    {0x53620, 0xe30a4124}, {0x53624, 0xe340402f}, {0x53628, 0xeef70ac0},
    {0x81150, 0xe5846060}, {0x81154, 0xe584305c},
};

static const struct { uint32_t a, w; } w_sig_target[] = {
    {0x7c498, 0xeb015a90}, {0x7c49c, 0xe3a03002}, {0x7c4a0, 0xe5c4330b}, {0x7c4a4, 0xe5840318},
    {0x7c4a8, 0xe584131c}, {0x7d150, 0xe5d4330b}, {0x7d154, 0xe3530002}, {0x7d158, 0x0a0000ef},
    {0x7d51c, 0xe30f3a30}, {0x7d520, 0xe3403039}, {0x7d524, 0xed9f7a0f}, {0x7d528, 0xedd37a62},
    {0x7d52c, 0xeef47ac7}, {0x7d530, 0xeef1fa10}, {0x7d578, 0xed948a97}, {0x7d57c, 0xeb015657},
    {0x7d580, 0xe2843fc6}, {0x7d584, 0xe1c320d0}, {0x7d588, 0xe0500002}, {0x7d58c, 0xe0c11003},
    {0x7d590, 0xebfe6a81}, {0x7d594, 0xedd47a94}, {0x7d598, 0xee787a27}, {0x7d59c, 0xee070a10},
    {0x7d5a0, 0xeeb47ae7}, {0x79fc4, 0xe3a03000}, {0x79fc8, 0xe58432bc}, {0x7a90c, 0xe3a00002},
    {0x7a910, 0xeb0040be}, {0x7a914, 0xe3a03001}, {0x7a918, 0xe58432bc}, {0x79f7c, 0xe5942108},
    {0x79f80, 0xe59432ac}, {0x79f84, 0xe2822a01}, {0x79f88, 0xe2833001}, {0x79f8c, 0xe5922010},
    {0x79f90, 0xe1530002},
};

static const struct { uint32_t a, w; } e_sig_target[] = {
    {0x7d168, 0xe30f6e78}, {0x7d16c, 0xe3406039}, {0x7d170, 0xe5963a70}, {0x7d174, 0xe3730001},
    {0x7d178, 0x0a00004b}, {0x7d2ac, 0xeb01570b}, {0x7d2b0, 0xe2843fce}, {0x7d2b4, 0xe1c320d0},
    {0x7d2b8, 0xe0500002}, {0x7d2bc, 0xe0c11003}, {0x7d2c0, 0xebfe6b35}, {0x7d2c4, 0xedd47a93},
    {0x7d2c8, 0xee070a10}, {0x7d2cc, 0xeeb47ae7}, {0x7d2d0, 0xeef1fa10}, {0x7d2d4, 0xdaffff93},
};
static const struct { uint32_t a, w; } zl_sig_target[] = {
    {0x7a934, 0xedd47a8f}, {0x7a938, 0xed940a86}, {0x7a940, 0xedd40a8e}, {0x7a960, 0xe3a01000}, {0x7a968, 0xebff632b},
    {0x7c26c, 0xedd60a2b}, {0x7c28c, 0xed940a88}, {0x7c290, 0xebff5ce1},
};

static const struct { uint32_t a, w; } t_sig_target[] = {
    {0x852a8, 0xe92d40f0}, {0x852ac, 0xe24dd00c}, {0x852b0, 0xe1a04000}, {0x852b4, 0xe1a07002},
    {0x852b8, 0xe30105a8}, {0x852bc, 0xe340003a}, {0x852c0, 0xe1a06001}, {0x852c4, 0xe1a05003},
    {0x852c8, 0xe3a03000}, {0x852cc, 0xe58d3004}, {0x852d0, 0xebfe497b}, {0x852d4, 0xe1a02007},
    {0x852d8, 0xe3a01027}, {0x852dc, 0xe1a00004}, {0x852e0, 0xebfffe46}, {0x852e4, 0xe28d2004},
    {0x852e8, 0xe3a01021}, {0x852ec, 0xe1a00004}, {0x852f0, 0xebfffe87}, {0x852f4, 0xe59d2004},
    {0x852f8, 0xe1a00004}, {0x852fc, 0xe3a0102d}, {0x85300, 0xe0862002}, {0x85304, 0xebfffe3d},
    {0x85308, 0xe3550000}, {0x8530c, 0xe1a00004}, {0x85310, 0x0a000006}, {0x85314, 0xe3a0102c},
    {0x85318, 0xebfffdf9}, {0x8531c, 0xe30105a8}, {0x85320, 0xe340003a}, {0x85324, 0xebfe4c95},
    {0x85328, 0xe28dd00c}, {0x8532c, 0xe8bd80f0}, {0x85330, 0xe3012999}, {0x85334, 0xe3a0102c},
    {0x85338, 0xebfffe30}, {0x8533c, 0xeafffff6}, {0x84c00, 0xe92d4ff0}, {0x84c04, 0xe24dd02c},
    {0x84c08, 0xe6ef3072}, {0x84c0c, 0xe1a0bc22}, {0x84c10, 0xe3818080}, {0x84d14, 0xe92d4ff0},
    {0x84d18, 0xe24dd06c}, {0x84d1c, 0xe1a09001}, {0x84d20, 0xe1a0b002}, {0x84d24, 0xe58d203c},
    {0x84dcc, 0xe359006f}, {0x84dd0, 0x13590035}, {0x84dd4, 0xe2492021}, {0x84dd8, 0x03a03001},
    {0x84ddc, 0x13a03000}, {0x84de0, 0xe3520001}, {0x84de4, 0x93833001}, {0x84de8, 0xe153000a},
    {0x84dec, 0x1a000049}, {0x89ef4, 0xe1853006}, {0x89ef8, 0xe3570001}, {0x89efc, 0x03530000},
    {0x89f00, 0x0a000009}, {0x89f04, 0xe598c018}, {0x89f08, 0xe1a03007}, {0x89f0c, 0xe1a02006},
    {0x89f10, 0xe1a01005}, {0x89f14, 0xe1a00004}, {0x89f18, 0xe59ce00c}, {0x89f1c, 0xe1a0c00e},
    {0x89f20, 0xe28dd010}, {0x89f24, 0xe8bd41f0}, {0x89f28, 0xe12fff1c}, {0x210238, 0x00084f30},
    {0x21023c, 0x00000000}, {0x210240, 0x00085268}, {0x210244, 0x000852a8}, {0x210248, 0x00085380},
    {0x21024c, 0x000853e0}, {0x210250, 0x000854c0}, {0x210254, 0x000854f8}, {0x210258, 0x000854f0},
    {0x21025c, 0x00000000}, {0x210260, 0x00000000}, {0x210264, 0x0008543c}, {0x210268, 0x00085340},
    {0x21026c, 0x000855c0}, {0x210270, 0x000856ac}, {0x553c0, 0xe286203c}, {0x553c4, 0xe5872034},
    {0x553c8, 0xf4430a8f}, {0x553cc, 0xe1a01003}, {0x553d0, 0xeb00d27a}, {0x553d4, 0xe1a00008},
    {0x53de4, 0xe7e030d3}, {0x53de8, 0xeb00d82d}, {0x53dec, 0xe3a02001},
};

static const struct { uint32_t a, w; } tp_sig_target[] = {
    {0x7cae4, 0xe59f2024}, {0x7cae8, 0xe30d3a88}, {0x7caec, 0xe340302f}, {0x7caf0, 0xe5832008},
    {0x7cb10, 0x0039fb40}, {0x7cb14, 0x0039fb78}, {0x7d064, 0xe59f3074}, {0x7d068, 0xe30d5a88},
    {0x7d06c, 0xe340502f}, {0x7d070, 0xe5853008}, {0x7d0e0, 0x0039fb40}, {0x7a680, 0xe30d7a88},
    {0x7a684, 0xe340702f}, {0x7a690, 0xe597c008}, {0x655cc, 0xe3404039}, {0x65870, 0xedd44a44},
    {0x65920, 0xe594b144}, {0x80b70, 0xe30f3a30}, {0x80b74, 0xe3403039}, {0x80b78, 0xe593c0ec},
    {0x80b94, 0xe5dee012}, {0x80bc8, 0xe5930000}, {0x80bd8, 0xeb019f0f},
};

static const struct { uint32_t a, w; } tr_sig_target[] = {
    {0x8190c, 0xe30d4d00}, {0x81910, 0xe340402f}, {0x81914, 0xe30f5a30}, {0x81918, 0xe3405039},
    {0x8191c, 0xe5d42000}, {0x81920, 0xe5d41001}, {0x8192c, 0xe5d52102}, {0x81938, 0xe5d43000},
    {0x8193c, 0xe5d52101}, {0x81944, 0x03013680}, {0x81948, 0x0340302e},
};
static const struct { uint32_t a, w; } cpl_sig_target[] = {
    {0x7ce00, 0xe30b2c98}, {0x7ce0c, 0xe284008c}, {0x7ce1c, 0xe30d20e4}, {0x7ce28, 0xe284009c},
    {0x7ce38, 0xe3092eb0}, {0x7ce44, 0xe28400ac}, {0x78fb0, 0xe92d40f0}, {0x78fb4, 0xe1a05000},
    {0x78c2c, 0xe5913000}, {0x78c30, 0xe92d4070}, {0x7bc98, 0xe92d4ff0}, {0x7bca4, 0xe5913000},
    {0x7d0e4, 0xe92d4ff0}, {0x7d0f0, 0xe5913000}, {0x79eb0, 0xe5913000}, {0x79eb4, 0xe92d4ff0},
    {0xd3ffc, 0xe92d43f0}, {0xd4000, 0xe1a06000}, {0xd4004, 0xe590e008}, {0x546b4, 0xe30a3124},
    {0x546b8, 0xe340302f}, {0x81c94, 0xe30f3a30}, {0x81c98, 0xe3403039}, {0x81c9c, 0xe5d320f1},
    {0x833e8, 0xe92d4030}, {0x833ec, 0xe3014590}, {0x833f8, 0xe3a03029},
};

#else /* SGTAP_TARGET_S4U16K_REVA (default) */
/* ---- Saturn 4 Ultra 16K Rev A (V1.5.9, zhinengpai-3dbs009, default) ---- */
#define SG_BOARD          "16K Rev A V1.5.9"
#define SG_HAS_HEATER     1
#define SG_HAS_CPL        1
#define SG_FSM_PROBE_OFF  0x50u           /* P + 0x4c + 4: PROBE handler ptr in heap RAM */
#define SG_FSM_LEVEL_OFF  0x60u           /* P + 0x5c + 4: LEVEL handler ptr in heap RAM */
#define SG_FSM_S1_SLOT    0x8cu           /* P + 0x8c: STAGE1 state slot for fsm_transition */
#define SG_FSM_S1_OFF     0x90u           /* P + 0x8c + 4: STAGE1 handler ptr in heap RAM */
#define SG_FSM_S2_OFF     0xa0u           /* P + 0x9c + 4: STAGE2 handler ptr in heap RAM */
#define SG_FSM_S3_OFF     0xb0u           /* P + 0xac + 4: STAGE3 handler ptr in heap RAM */
#define SG_FSM_PROBE_FN   0x78e80u
#define SG_FSM_LEVEL_FN   0x78afcu
#define SG_FSM_S1_FN      0x7bb68u
#define SG_FSM_S2_FN      0x7cfb4u
#define SG_FSM_S3_FN      0x79d80u
#define SG_FSM_TRANS      0xd3eccu        /* void fsm_transition(void *fsm, void *state_slot) */
#define SG_AXIS_IDLE      0x546b4u        /* int axis_is_idle(int axis): 0=Z, 1=Tilt */
#define SG_PO_WAC         0x254u          /* P + 0x254: Wait After Cure (float ms) */
#define SG_PO_WAL         0x258u          /* P + 0x258: Wait After Lift (float ms) */
#define SG_PO_S3_SUB      0x30au          /* P + 0x30a: STAGE3 sub-state (1..5) */
#define SG_PO_S3_T0       0x320u          /* P + 0x320: STAGE3 u64 ms timestamp */
#define SG_LCD_CMD        0x832b8u        /* int lcd_commit(void): sends {0x29,0,0,0} */
#define SG_LCD_COMMIT_CMD 0x29u           /* unused on 16K (hardcoded inside SG_LCD_CMD) */
#define SG_FAN_CTRL       0x81b64u        /* void fan_ctrl(int mode): 2 = exposing, 1 = idle */
#define SG_H_DEV          0x2fed38u
#define SG_H_SETSTATE     0x8aae0u
#define SG_MACH_TANK_RANGE2 0x1acu /* int32 C, lower restart delta */
static const struct { uint32_t a, w; } heat_range_sig_target[] = {
    {0x8a254, 0xe59821ac}, {0x8a258, 0xe0433002}, {0x8a264, 0xeeb47ae7},
};
#define SG_GAUGE_CS1237   0               /* UART /dev/ttyS1 strain gauge board (~5 Hz) */
#define SG_UV_PWM_FPGA    0
#define SG_SPI_RAW_STREAM 0
#define SG_STREAM_MIRX    1
#define SG_STREAM_MIRY    1
#define SG_LCD_W          15120u
#define SG_LCD_H          6230u
#define SG_LCD_MM_W       211.68
#define SG_LCD_MM_H       118.37
#define SG_RLE_MAXRUN     72u
#define SG_Z_MAX_MM       220.0
#define SG_PEEL_PEAKMIN   100.0
#define SG_FX_LEV_A       3.0
#define SG_FX_LEV_B       (-3.0)
#define SG_FX_DET_A       45.0
#define SG_FX_DET_B       3.0
#define SG_FX_LINE_MAX    32.0
#define SG_FX_LINE_MIN    8.0
#define SG_FX_RES_STD     100.0
#define SG_FX_RES_FLEX    204.7
#define SG_UISLEEP      1
#define SG_U_LOOP       0x188acu
#define SG_U_BACK       0x188b4u
#define SG_U_STUB       0x2c14b4u
#define SG_U_PLT        0x18598u
#define SG_GP1_A        0x7e930u
#define SG_GP2_A        0x7ea1cu
#define SG_TILT_PORTED  1
#define SG_T_OBJS       0x2fed30u
#define SG_T_OPS_ROM    0x210108u
#define SG_T_MUTEX      0x3a15a8u
#define SG_T_WREG       0x84ad0u
#define SG_T_RREG       0x84be4u
#define SG_T_MOVE       0x85178u
#define SG_B_QUEUE      0x2fdc28u
#define SG_B_QSEND      0xe86ecu
#define SG_TR_CUR       0x2fdd00u
#define SG_TR_FLAG      0x2e1681u
#define SG_PPTR         0x2eb6d8u
#define SG_PSTATE       0x30280cu
#define SG_MACH         0x39fa30u
#define SG_UI           0x39fe78u
#define SG_UI_EMODE     0xa70u
#define SG_MS_LEVEL     0x224u
#define SG_MS_FOREIGN   0x230u
#define SG_Z_PTR        0x2fa124u
#define SG_Z_MOVE       0x5361cu
#define SG_Z_STOP       0x535b8u
#define SG_Z_ARMED      0x2fdcb4u
#define SG_SAVE_MACH    0x686f4u
#define SG_SAVE_UI      0x68728u
#define SG_T_PROF       0x39fb40u
#define SG_T_PROFPTR    0x2fda90u
#define SG_PO_HDR       0x108
#define SG_PO_BOT       0x110
#define SG_PO_TRANS     0x114
#define SG_PO_ZT        0x220
#define SG_PO_THK       0x228
#define SG_PO_UV        0x248
#define SG_PO_EXPO      0x24c
#define SG_PO_EXTRA     0x250
#define SG_PO_WAIT      0x25c
#define SG_PO_LAYER     0x2ac
#define SG_PO_STATE     0x30b
#define SG_PO_FLAG      0x30c
#define SG_PO_START     0x318
#define SG_PO_XSTART    0x338
#define SG_RAMP         0x817d8u
#define SG_RAMP_W1      0xe30d4d00u
#define SG_RAMP_W3      0xe30f5a30u
#define SG_DSP_MUTEX    0x3a1590u       /* SPI transport pthread_mutex_t */
#define SG_DSP_CHAN     0x830acu        /* void spi_chan(unsigned ch): 0 display, 1 fan */
#define SG_DSP_PWM      0x883a8u        /* int pwm_set(int ch, int pct): ch0 UV (SoC pwm0), ch3 fan (link ch1) */
#define SG_DSP_PWM_FREQ 0u              /* 16K fan is FPGA SPI PWM (fixed period) */
#define SG_DSP_PWM_GET  0x883d8u        /* int pwm_get(int ch) */
#define SG_PWM_UV_CH    0
#define SG_PWM_FAN_CH   3
#define SG_MS_FAN_FREQ  0xccu
#define SG_MS_FAN_PWM   0xe0u           /* machine: fan PWM duty 0..255 (read by fan_ctrl) */
#define SG_UV_TEMP      0x2fef84u       /* float UV LED temp degC (0x2fee78 + 0x10c) */
#define SG_MX_UVON      0x81be4u        /* void uv_ctrl(int mode, int pwm): (2, u8 P+0x248) on, (1, 0) off */

static const struct { uint32_t a, w; } fan_sig_target[] = {
    {0x883a8, 0xe3510000}, {0x883ac, 0xba000003}, {0x883b0, 0xe30136b0},
    {0x883d8, 0xe30136b0}, {0x883dc, 0xe340302e}, {0x883e0, 0xe7930180},
    {0x8ae18, 0xe30e3e78}, {0x8ae1c, 0xe340302f}, {0x8ae24, 0xed938a43},
    {0x81bb4, 0xedd37a38}, {0x81bb8, 0xe3a00003}, {0x81bd8, 0xea0019f2},
};

static const struct { uint32_t a, w; } dsp_sig_target[] = {
    {0x830ac, 0xe92d4070}, {0x830b0, 0xe30e5458}, {0x830b4, 0xe340502f},
    {0x883a8, 0xe3510000}, {0x883ac, 0xba000003}, {0x883b0, 0xe30136b0},
    {0x81be4, 0xe3500001}, {0x81be8, 0x9a00000a}, {0x81bec, 0xe3500002},
};

static const struct { uint32_t a, w; } h_sig_target[] = {
    {0x4dcc0, 0xe92d4010}, {0x4dcc4, 0xeb01bf7b}, {0x4dcc8, 0xe30f3a30}, {0x4dccc, 0xe3403039},
    {0x4dcd0, 0xe350000a}, {0x4dcd4, 0x05930198}, {0x4dcd8, 0x159301a0}, {0x4dcdc, 0xe8bd8010},
    {0x686f4, 0xe92d4070}, {0x686f8, 0xe30d464c}, {0x68708, 0xe30b0554}, {0x6870c, 0xe3400034},
    {0x68710, 0xebfff941}, {0x68724, 0xe8bd8070},
    {0x68728, 0xe92d4070}, {0x6872c, 0xe30d464c}, {0x6873c, 0xe30a0d50}, {0x68740, 0xe3400034},
    {0x68744, 0xebfffdb9}, {0x68758, 0xe8bd8070},
    {0x8aad0, 0xe30e3d38}, {0x8aad4, 0xe340302f}, {0x8aad8, 0xe5930114}, {0x8aae0, 0xe30e3d38},
    {0x8aae4, 0xe340302f}, {0x8aae8, 0xe5830114}, {0x8aaec, 0xe3a00000},
    {0xbdab8, 0xe3023808}, {0xbdabc, 0xe3403030}, {0xbdac0, 0xe5930004},
    {0x6516c, 0xe5d51014}, {0x65188, 0xe5c41004}, {0x65558, 0xe2841f65},
    {0x48b0c, 0xe5d46015}, {0x48b28, 0xe5c43015}, {0x48b50, 0xe5d32014}, {0x48b58, 0xe5c32014},
    {0x4caf8, 0xe5d33015}, {0x4cb44, 0xe5d33014},
    {0x5361c, 0xe92d43f0}, {0x53620, 0xe30a4124}, {0x53624, 0xe340402f}, {0x53628, 0xeef70ac0},
    {0x81020, 0xe5846060}, {0x81024, 0xe584305c},
};

static const struct { uint32_t a, w; } w_sig_target[] = {
    {0x7c368, 0xeb015a90}, {0x7c36c, 0xe3a03002}, {0x7c370, 0xe5c4330b}, {0x7c374, 0xe5840318},
    {0x7c378, 0xe584131c}, {0x7d020, 0xe5d4330b}, {0x7d024, 0xe3530002}, {0x7d028, 0x0a0000ef},
    {0x7d3ec, 0xe30f3a30}, {0x7d3f0, 0xe3403039}, {0x7d3f4, 0xed9f7a0f}, {0x7d3f8, 0xedd37a62},
    {0x7d3fc, 0xeef47ac7}, {0x7d400, 0xeef1fa10}, {0x7d448, 0xed948a97}, {0x7d44c, 0xeb015657},
    {0x7d450, 0xe2843fc6}, {0x7d454, 0xe1c320d0}, {0x7d458, 0xe0500002}, {0x7d45c, 0xe0c11003},
    {0x7d460, 0xebfe6acd}, {0x7d464, 0xedd47a94}, {0x7d468, 0xee787a27}, {0x7d46c, 0xee070a10},
    {0x7d470, 0xeeb47ae7}, {0x79e94, 0xe3a03000}, {0x79e98, 0xe58432bc}, {0x7a7dc, 0xe3a00002},
    {0x7a7e0, 0xeb0040be}, {0x7a7e4, 0xe3a03001}, {0x7a7e8, 0xe58432bc},
    {0x79e4c, 0xe5942108}, {0x79e50, 0xe59432ac}, {0x79e54, 0xe2822a01}, {0x79e58, 0xe2833001},
    {0x79e5c, 0xe5922010}, {0x79e60, 0xe1530002},
};

static const struct { uint32_t a, w; } e_sig_target[] = {
    {0x7d038, 0xe30f6e78}, {0x7d03c, 0xe3406039}, {0x7d040, 0xe5963a70}, {0x7d044, 0xe3730001}, {0x7d048, 0x0a00004b},
    {0x7d17c, 0xeb01570b}, {0x7d180, 0xe2843fce}, {0x7d184, 0xe1c320d0}, {0x7d188, 0xe0500002}, {0x7d18c, 0xe0c11003},
    {0x7d190, 0xebfe6b81}, {0x7d194, 0xedd47a93}, {0x7d198, 0xee070a10}, {0x7d19c, 0xeeb47ae7}, {0x7d1a0, 0xeef1fa10},
    {0x7d1a4, 0xdaffff93},
};
static const struct { uint32_t a, w; } zl_sig_target[] = {
    {0x7a804, 0xedd47a8f}, {0x7a808, 0xed940a86}, {0x7a810, 0xedd40a8e}, {0x7a830, 0xe3a01000}, {0x7a838, 0xebff6377},
    {0x7c13c, 0xedd60a2b}, {0x7c15c, 0xed940a88}, {0x7c160, 0xebff5d2d},
};

static const struct { uint32_t a, w; } t_sig_target[] = {
    {0x85178, 0xe92d40f0}, {0x8517c, 0xe24dd00c}, {0x85180, 0xe1a04000}, {0x85184, 0xe1a07002},
    {0x85188, 0xe30105a8}, {0x8518c, 0xe340003a}, {0x85190, 0xe1a06001}, {0x85194, 0xe1a05003},
    {0x85198, 0xe3a03000}, {0x8519c, 0xe58d3004}, {0x851a0, 0xebfe49c7}, {0x851a4, 0xe1a02007},
    {0x851a8, 0xe3a01027}, {0x851ac, 0xe1a00004}, {0x851b0, 0xebfffe46}, {0x851b4, 0xe28d2004},
    {0x851b8, 0xe3a01021}, {0x851bc, 0xe1a00004}, {0x851c0, 0xebfffe87}, {0x851c4, 0xe59d2004},
    {0x851c8, 0xe1a00004}, {0x851cc, 0xe3a0102d}, {0x851d0, 0xe0862002}, {0x851d4, 0xebfffe3d},
    {0x851d8, 0xe3550000}, {0x851dc, 0xe1a00004}, {0x851e0, 0x0a000006}, {0x851e4, 0xe3a0102c},
    {0x851e8, 0xebfffdf9}, {0x851ec, 0xe30105a8}, {0x851f0, 0xe340003a}, {0x851f4, 0xebfe4ce1},
    {0x851f8, 0xe28dd00c}, {0x851fc, 0xe8bd80f0}, {0x85200, 0xe3012999}, {0x85204, 0xe3a0102c},
    {0x85208, 0xebfffe30}, {0x8520c, 0xeafffff6}, {0x84ad0, 0xe92d4ff0}, {0x84ad4, 0xe24dd02c},
    {0x84ad8, 0xe6ef3072}, {0x84adc, 0xe1a0bc22}, {0x84ae0, 0xe3818080}, {0x84be4, 0xe92d4ff0},
    {0x84be8, 0xe24dd06c}, {0x84bec, 0xe1a09001}, {0x84bf0, 0xe1a0b002}, {0x84bf4, 0xe58d203c},
    {0x84c9c, 0xe359006f}, {0x84ca0, 0x13590035}, {0x84ca4, 0xe2492021}, {0x84ca8, 0x03a03001},
    {0x84cac, 0x13a03000}, {0x84cb0, 0xe3520001}, {0x84cb4, 0x93833001}, {0x84cb8, 0xe153000a},
    {0x84cbc, 0x1a000049}, {0x89dc4, 0xe1853006}, {0x89dc8, 0xe3570001}, {0x89dcc, 0x03530000},
    {0x89dd0, 0x0a000009}, {0x89dd4, 0xe598c018}, {0x89dd8, 0xe1a03007}, {0x89ddc, 0xe1a02006},
    {0x89de0, 0xe1a01005}, {0x89de4, 0xe1a00004}, {0x89de8, 0xe59ce00c}, {0x89dec, 0xe1a0c00e},
    {0x89df0, 0xe28dd010}, {0x89df4, 0xe8bd41f0}, {0x89df8, 0xe12fff1c}, {0x210108, 0x00084e00},
    {0x21010c, 0x00000000}, {0x210110, 0x00085138}, {0x210114, 0x00085178}, {0x210118, 0x00085250},
    {0x21011c, 0x000852b0}, {0x210120, 0x00085390}, {0x210124, 0x000853c8}, {0x210128, 0x000853c0},
    {0x21012c, 0x00000000}, {0x210130, 0x00000000}, {0x210134, 0x0008530c}, {0x210138, 0x00085210},
    {0x21013c, 0x00085490}, {0x210140, 0x0008557c}, {0x55290, 0xe286203c}, {0x55294, 0xe5872034},
    {0x55298, 0xf4430a8f}, {0x5529c, 0xe1a01003}, {0x552a0, 0xeb00d27a}, {0x552a4, 0xe1a00008},
    {0x53de4, 0xe7e030d3}, {0x53de8, 0xeb00d7e1}, {0x53dec, 0xe3a02001},
};

static const struct { uint32_t a, w; } tp_sig_target[] = {
    {0x7c9b4, 0xe59f2024}, {0x7c9b8, 0xe30d3a88}, {0x7c9bc, 0xe340302f}, {0x7c9c0, 0xe5832008},
    {0x7c9e0, 0x0039fb40}, {0x7c9e4, 0x0039fb78}, {0x7cf34, 0xe59f3074}, {0x7cf38, 0xe30d5a88},
    {0x7cf3c, 0xe340502f}, {0x7cf40, 0xe5853008}, {0x7cfb0, 0x0039fb40}, {0x7a550, 0xe30d7a88},
    {0x7a554, 0xe340702f}, {0x7a560, 0xe597c008}, {0x6549c, 0xe3404039}, {0x65740, 0xedd44a44},
    {0x657f0, 0xe594b144},
    {0x80a40, 0xe30f3a30}, {0x80a44, 0xe3403039}, {0x80a48, 0xe593c0ec}, {0x80a64, 0xe5dee012},
    {0x80a98, 0xe5930000}, {0x80aa8, 0xeb019f0f},
};

static const struct { uint32_t a, w; } tr_sig_target[] = {
    {0x817dc, 0xe30d4d00}, {0x817e0, 0xe340402f}, {0x817e4, 0xe30f5a30}, {0x817e8, 0xe3405039}, {0x817ec, 0xe5d42000},
    {0x817f0, 0xe5d41001}, {0x817fc, 0xe5d52102}, {0x81808, 0xe5d43000}, {0x8180c, 0xe5d52101},
    {0x81814, 0x03013680}, {0x81818, 0x0340302e},
};
static const struct { uint32_t a, w; } cpl_sig_target[] = {
    {0x7ccd0, 0xe30b2b68}, {0x7ccdc, 0xe284008c}, {0x7ccec, 0xe30c2fb4}, {0x7ccf8, 0xe284009c},
    {0x7cd08, 0xe3092d80}, {0x7cd14, 0xe28400ac}, {0x78e80, 0xe92d40f0}, {0x78e84, 0xe1a05000},
    {0x78afc, 0xe5913000}, {0x78b00, 0xe92d4070}, {0x7bb68, 0xe92d4ff0}, {0x7bb74, 0xe5913000},
    {0x7cfb4, 0xe92d4ff0}, {0x7cfc0, 0xe5913000}, {0x79d80, 0xe5913000}, {0x79d84, 0xe92d4ff0},
    {0xd3ecc, 0xe92d43f0}, {0xd3ed0, 0xe1a06000}, {0xd3ed4, 0xe590e008}, {0x546b4, 0xe30a3124},
    {0x546b8, 0xe340302f}, {0x81b64, 0xe30f3a30}, {0x81b68, 0xe3403039}, {0x81b6c, 0xe5d320f1},
    {0x832b8, 0xe92d4030}, {0x832bc, 0xe3014590}, {0x832c8, 0xe3a03029},
};
#endif

/* Safe hardware bounds for levelling force (I205 E) and foreign-matter limit (I206 C):
 * ~1.0..10.0 kg (level) and ~1.5..12.0 kg (foreign) scaled to each gauge's app units (raw / 100). */
#define SG_MS_LEVEL_LO     (SG_GAUGE_CS1237 ? 4000  : 1000)
#define SG_MS_LEVEL_HI     (SG_GAUGE_CS1237 ? 40000 : 10000)
#define SG_MS_FOREIGN_LO   (SG_GAUGE_CS1237 ? 6000  : 1500)
#define SG_MS_FOREIGN_HI   (SG_GAUGE_CS1237 ? 48000 : 12000)
#define SG_MS_FOREIGN_DEF  (SG_GAUGE_CS1237 ? 30000 : 3000)

#ifndef SG_GAUGE_K_DEFAULT
#define SG_GAUGE_K_DEFAULT (SG_GAUGE_CS1237 ? 400.0 : 100.33)
#endif

/* Stock axis struct field offsets (identical across all 6 targets: Z axis and tilt X axis). */
#define SG_AX_MM_PER_STEP   0x18u  /* double: mm/step (Z) or deg/step (tilt) */
#define SG_AX_HSPD          0x28u  /* float:  homing speed */
#define SG_AX_ZERO_MM       0x38u  /* float:  soft lower limit / zero position (mm) */
#define SG_AX_MAX_STEPS     0x3cu  /* int32:  max travel (steps) */
#define SG_AX_MIN_STEPS     0x40u  /* int32:  soft lower limit (steps) */
#define SG_AX_STATE         0x49u  /* uint8:  3 = idle */
#define SG_AX_HOMED         0x4au  /* uint8:  1 = homed */
#define SG_AX_POS_STEPS     0x50u  /* int32:  position / move target (steps) */

/* Stock SG_MACH (H_MACH) field offsets shared across modules. */
#define SG_MACH_Z_INITSPD   0x4cu  /* float,  I5 E   Z initial speed (mm/s) */
#define SG_MACH_MIX_SPD     0xc4u  /* float,  Z move speed (mm/s) */
/* Vat heater targets in SG_MACH (valid only when SG_HAS_HEATER == 1 / guarded by h_heat). */
#define SG_MACH_TANK_MAX    0x194u /* int32:  max tank temp (C) */
#define SG_MACH_TANK_PRINT  0x198u /* int32:  print tank temp target (C) */
#define SG_MACH_TANK_PRE    0x1a0u /* int32:  pre-heat tank temp target (C) */
#define SG_MACH_TANK_ONCE   0x1a4u /* int32:  single-cycle heat timeout (min, I7 P35) */
/* Probe / auto-levelling fields in SG_MACH (shifted by -0x2c when SG_HAS_HEATER == 0). */
#if !SG_HAS_HEATER
#define SG_MACH_DET_A       0x1c8u /* float,  I204 A resin detection start (mm) */
#define SG_MACH_DET_B       0x1ccu /* float,  I204 B resin detection end (mm) */
#define SG_MACH_DET_SPD     0x1d4u /* float,  I204 D resin detection speed (mm/s) */
#define SG_MACH_PROBE_THS   0x1d8u /* int32,  I204 E probe trigger threshold */
#define SG_MACH_LEV_A       0x1e8u /* float,  I205 A auto-levelling start (mm) */
#define SG_MACH_LEV_B       0x1ecu /* float,  I205 B auto-levelling end (mm) */
#define SG_MACH_LEV_STEP    0x1f0u /* float,  I205 C auto-levelling step (mm) */
#define SG_MACH_LEV_SPD     0x1f4u /* float,  I205 D auto-levelling speed (mm/s) */
#else
#define SG_MACH_DET_A       0x1f4u /* float,  I204 A resin detection start (mm) */
#define SG_MACH_DET_B       0x1f8u /* float,  I204 B resin detection end (mm) */
#define SG_MACH_DET_SPD     0x200u /* float,  I204 D resin detection speed (mm/s) */
#define SG_MACH_PROBE_THS   0x204u /* int32,  I204 E probe trigger threshold */
#define SG_MACH_LEV_A       0x214u /* float,  I205 A auto-levelling start (mm) */
#define SG_MACH_LEV_B       0x218u /* float,  I205 B auto-levelling end (mm) */
#define SG_MACH_LEV_STEP    0x21cu /* float,  I205 C auto-levelling step (mm) */
#define SG_MACH_LEV_SPD     0x220u /* float,  I205 D auto-levelling speed (mm/s) */
#endif

#endif
