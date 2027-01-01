#include <psyz.h>
#include <psyz/log.h>
#include <libetc.h>
#include <joypad.h>
#include <string.h>

static int s_joypad_inited = 0;

void MyPadInit(int mode) {
    (void)mode;
    if (!s_joypad_inited) {
        joypad_init();
        s_joypad_inited = 1;
    }
}

static u_long ReadN64Buttons(joypad_inputs_t in) {
    u_long pressed = 0;

    if (in.btn.d_up || in.stick_y > 32) {
        pressed |= PADLup;
    }
    if (in.btn.d_down || in.stick_y < -32) {
        pressed |= PADLdown;
    }
    if (in.btn.d_left || in.stick_x < -32) {
        pressed |= PADLleft;
    }
    if (in.btn.d_right || in.stick_x > 32) {
        pressed |= PADLright;
    }
    if (in.btn.a) {
        pressed |= PADRright; // Circle (confirm in FF7)
    }
    if (in.btn.b) {
        pressed |= PADRdown; // Cross (cancel / run in FF7)
    }
    if (in.btn.c_up) {
        pressed |= PADRup; // Triangle (menu)
    }
    if (in.btn.c_down) {
        pressed |= PADRleft; // Square (switch / materia)
    }
    if (in.btn.c_left) {
        pressed |= PADL2;
    }
    if (in.btn.c_right) {
        pressed |= PADR2;
    }
    if (in.btn.l) {
        pressed |= PADL1;
    }
    if (in.btn.r) {
        pressed |= PADR1;
    }
    if (in.btn.z) {
        pressed |= PADselect;
    }
    if (in.btn.start) {
        pressed |= PADstart;
    }
    return pressed;
}

void Psyz_PadsPoll(void) {
    char frame[PSYZ_PAD_BUF_LEN];

    if (!s_joypad_inited) {
        MyPadInit(0);
    }
    joypad_poll();

    joypad_inputs_t in = joypad_get_inputs(JOYPAD_PORT_1);
    u_long pressed = ReadN64Buttons(in);
    PsyzControllerKind kind = Psyz_PadsSetKind(0, 0, PSYZ_CTRL_QUERY_KIND);

    memset(frame, 0, sizeof(frame));
    frame[0] = 0x00;
    frame[1] = (char)kind;
    switch (kind) {
    case PSYZ_CTRL_ANALOG_PAD:
    case PSYZ_CTRL_ANALOG_STICK:
        frame[2] = (char)(~(pressed >> 8) & 0xFF);
        frame[3] = (char)(~pressed & 0xFF);
        frame[4] = (char)0x80;
        frame[5] = (char)0x80;
        frame[6] = (char)(0x80 + in.stick_x);
        frame[7] = (char)(0x80 - in.stick_y);
        break;
    case PSYZ_CTRL_DIGITAL_PAD:
    default:
        frame[1] = (char)PSYZ_CTRL_DIGITAL_PAD;
        frame[2] = (char)(~(pressed >> 8) & 0xFF);
        frame[3] = (char)(~pressed & 0xFF);
        break;
    }
    Psyz_PadsSet(0, frame, sizeof(frame));

    memset(frame, 0xFF, sizeof(frame));
    Psyz_PadsSet(1, frame, sizeof(frame));
}
