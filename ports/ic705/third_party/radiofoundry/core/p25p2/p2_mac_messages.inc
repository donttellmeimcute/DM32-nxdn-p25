/* SPDX-License-Identifier: GPL-3.0-or-later */
enum {
    P2_MCO_GRP_V_CH_USR_EXT = 0x21, P2_MCO_RELEASE = 0x31,
    P2_MCO_MOT_REGROUP_USER = 0x80, P2_MCO_MOT_REGROUP_UPDATE = 0x83,
    P2_MCO_MOT_REGROUP_USER_EXT = 0xA0, P2_MFID_MOTOROLA = 0x90,
};

static unsigned p2_mac_message_size(const uint8_t *p, unsigned available)
{
    if (available >= 2 && p[1] == P2_MFID_MOTOROLA) {
        switch (p[0]) {
        case P2_MCO_MOT_REGROUP_USER: return 8;
        case P2_MCO_MOT_REGROUP_UPDATE: return 7;
        case P2_MCO_MOT_REGROUP_USER_EXT: return available >= 3 && (p[2] & 63u) == 16 ? 16 : 0;
        default: break;
        }
    }
    switch (p[0]) {
    case P2_MCO_GRP_V_CH_USR: return 7;
    case P2_MCO_GRP_V_CH_USR_EXT: return 14;
    case 0x30: return 5;   // power control signal quality
    case P2_MCO_RELEASE: return 7;
    case 0x42: return 9;   // group voice channel grant update
    case 0x7B: return 11;  // network status broadcast
    case 0x7C: return 10;  // adjacent status broadcast
    default:
        if ((p[0] >> 6) == 2u && available >= 3u) {
            unsigned size = p[2] & 63u;
            return size >= 3u ? size : 0u;
        }
        return 0;
    }
}

static void p2_mac_messages(p2_mac *m, const uint8_t *p, unsigned available, bool sacch)
{
    while (available && p[0] != P2_MCO_NULL) {
        unsigned size = p2_mac_message_size(p, available);
        if (!size || size > available)
            break;
        bool motorola = p[1] == P2_MFID_MOTOROLA &&
                        (p[0] == P2_MCO_MOT_REGROUP_USER || p[0] == P2_MCO_MOT_REGROUP_USER_EXT);
        bool extended = p[0] == P2_MCO_GRP_V_CH_USR_EXT || (motorola && p[0] == P2_MCO_MOT_REGROUP_USER_EXT);
        if ((p[0] == P2_MCO_GRP_V_CH_USR || extended || motorola) && !m->user) {
            const uint8_t *fields = p + (motorola ? (extended ? 3 : 2) : 1);
            m->user = true;
            m->svc = motorola ? fields[0] & P2_SVC_ENCRYPTED : fields[0];
            m->user_group = (uint16_t)(fields[1] << 8 | fields[2]);
            m->user_source = (uint32_t)fields[3] << 16 | (uint32_t)fields[4] << 8 | fields[5];
            if (extended)
                for (unsigned i = 6; i < 13; ++i)
                    m->user_suid = m->user_suid << 8 | fields[i];
        } else if (p[0] == P2_MCO_RELEASE && m->opcode == P2_MAC_ACTIVE && sacch && !m->release_target) {
            m->release_flags = p[1];
            m->release_target = (uint32_t)p[2] << 16 | (uint32_t)p[3] << 8 | p[4];
            m->release_nac = (uint16_t)((p[5] & 15u) << 8 | p[6]);
        }
        p += size;
        available -= size;
    }
}
