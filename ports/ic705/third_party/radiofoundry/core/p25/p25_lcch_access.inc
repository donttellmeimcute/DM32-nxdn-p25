/* SPDX-License-Identifier: GPL-3.0-or-later */

enum { LCCH_RESPONSE_MS = 500, LCCH_ATTEMPTS = 5, LCCH_RANDOM_SLOTS = 5 };

static void lcch_access_tick(p25_follow_t *f, uint32_t now)
{
	p25_follow_acc_t *a = &f->acc;
	if (!f->view.cc_access || !(f->cfg->flags & P25_FOLLOW_TX) || !f->cfg->unit_id ||
	    f->view.wacn > 0xFFFFFu || f->view.sysid > 0xFFFu)
		return;
	acc_registration_tick(f, now);
	if (a->pend == NO_OP || (a->pend == P25_ISP_GRP_V_REQ && !a->ptt))
		return;
	if (a->sent) {
		bool queued = f->view.req == P25_REQ_QUEUED;
		if (!elapsed(now, a->t_sent, queued ? P25_ACC_QUEUE_MS : LCCH_RESPONSE_MS))
			return;
		if (queued || ++a->tries >= LCCH_ATTEMPTS) {
			acc_no_answer(f, now);
			hunt_start(f, now);
			return;
		}
		a->sent = false;
		// BBAE 3.9 uses 30 ms for dual LCCH and 60 ms for single LCCH.
		unsigned slot_ms = a->lcch_dual ? 30 : 60;
		a->t_next = now + acc_rand(f, LCCH_RANDOM_SLOTS * slot_ms + 1);
		return;
	}
	if ((int32_t)(now - a->t_next) < 0 || !a->heard)
		return;
	uint32_t hz = p25_follow_lcch_tx_hz(f);
	if (!hz) {
		if (!elapsed(now, a->t_next, LCCH_RESPONSE_MS))
			return;
		if (a->pend == P25_ISP_GRP_V_REQ) {
			f->view.req = P25_REQ_NO_CHAN;
			acc_drop(f);
		} else {
			acc_no_answer(f, now);
		}
		return;
	}
	uint32_t source = a->pend == P25_ISP_U_REG_REQ ? f->cfg->unit_id : p25_follow_source(f);
	uint8_t result = f->hooks->send_lcch(hz, a->pend, f->cfg->talk_group, source, f->ctx);
	if (result == P25_LCCH_DEFER) {
		if (elapsed(now, a->t_next, LCCH_RESPONSE_MS))
			acc_no_answer(f, now);
		return;
	}
	if (result != P25_LCCH_SENT_SINGLE && result != P25_LCCH_SENT_DUAL) {
		count8(&f->view.send_fail);
		acc_no_answer(f, now);
		return;
	}
	a->lcch_dual = result == P25_LCCH_SENT_DUAL;
	a->sent = true;
	a->t_sent = now;
	if (a->pend == P25_ISP_U_REG_REQ)
		count8(&f->view.reg_tx);
	else if (a->pend == P25_ISP_GRP_AFF_REQ)
		count8(&f->view.aff_tx);
	else {
		a->voice_sent = true;
		count8(&f->view.req_tx);
	}
}
