/* SPDX-License-Identifier: GPL-3.0-or-later */

static bool mbt_data_crc(const uint8_t data[P25_TSBK_BYTES])
{
	uint32_t crc = 0;
	for (unsigned i = 0; i < 8; i++) {
		crc ^= (uint32_t)data[i] << 24;
		for (unsigned b = 0; b < 8; b++)
			crc = (crc << 1) ^ (crc & 0x80000000u ? 0x04C11DB7u : 0);
	}
	return ~crc == ((uint32_t)data[8] << 24 | (uint32_t)data[9] << 16 | (uint32_t)data[10] << 8 | data[11]);
}

static void follow_mbt(p25_follow_t *f, const p25_mbt_t *h, const p25_rx_unit_t *u,
		       const uint8_t head[P25_TSBK_BYTES], uint32_t now)
{
	if (f->view.cc_tdma || h->format != P25_PDU_FMT_AMBTC || h->sap != 61 || h->mfid || h->blocks != 1 ||
	    !(head[0] & 0x20u) || u->nsyms < p25_block_end_sym(1) ||
	    (f->view.state == P25_FOLLOW_CONTROL && u->nac != f->view.nac) ||
	    (h->opcode != P25_OP_GRP_V_GRANT && h->opcode != P25_OP_NET_STS_BCST && h->opcode != P25_OP_RFSS_STS_BCST))
		return;
	uint8_t data[P25_TSBK_BYTES];
	if (p25_block_read(u->air, 1, data) < 0 || !mbt_data_crc(data)) {
		f->view.crc_fail++;
		return;
	}

	// Present the common fields in TSBK order and pass Channel (R) separately.
	uint8_t blk[P25_TSBK_BYTES] = { P25_TSBK_LB | h->opcode };
	uint16_t inbound;
	if (h->opcode == P25_OP_GRP_V_GRANT) {
		blk[2] = head[8];
		memcpy(blk + 3, data + 2, 2);
		memcpy(blk + 5, data + 6, 2);
		memcpy(blk + 7, head + 3, 3);
		inbound = (uint16_t)(data[4] << 8 | data[5]);
	} else if (h->opcode == P25_OP_NET_STS_BCST) {
		blk[2] = head[3];
		memcpy(blk + 3, data, 2);
		blk[5] = (uint8_t)((data[2] & 0xF0u) | (head[4] & 15u));
		blk[6] = head[5];
		memcpy(blk + 7, data + 3, 2);
		blk[9] = data[7];
		inbound = (uint16_t)(data[5] << 8 | data[6]);
	} else {
		memcpy(blk + 2, head + 3, 3);
		memcpy(blk + 5, data, 4);
		blk[9] = data[6];
		inbound = (uint16_t)(data[4] << 8 | data[5]);
	}
	uint16_t status = (uint16_t)(u->nsyms / 36);
	if (status)
		f->acc.busy = p25_status_get(u->air, status - 1) == P25_SS_BUSY;
	f->view.blocks++;
	on_block(f, blk, inbound, u->nac, now);
}
