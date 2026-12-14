//! Reliable, ordered messages over UDP (used by the server; the C client
//! has the same logic in `ngm_client.c`).
//!
//! Sender: every message gets the next 16-bit sequence number and is sent at
//! once; it is sent again after a retransmission timeout (from the measured
//! round trip, doubled on every repeat) until an `Ack` covers it. At most
//! [`WINDOW`] messages are in flight; more wait in a queue.
//!
//! Receiver: delivers messages strictly in order, keeps early ones (up to
//! [`WINDOW`] ahead) and answers every `Rel` with an `Ack` (`next` = first
//! missing number, `mask` = which of the 32 after it are already there).

use crate::Message;
use std::collections::VecDeque;
use std::time::{Duration, Instant};

/// Messages in flight at most (and how far ahead a receiver buffers).
pub const WINDOW: u16 = 64;
/// Messages waiting behind the window at most; more means the peer does not
/// keep up and should be dropped.
pub const MAX_QUEUED: usize = 2048;
/// A message unacknowledged this long means the connection is broken.
pub const GIVE_UP: Duration = Duration::from_secs(20);

const MIN_RTO_MS: f32 = 60.0;
const MAX_RTO_MS: f32 = 2000.0;

struct Pending {
    seq: u16,
    msg: Message,
    first_sent: Instant,
    last_sent: Instant,
    sends: u32,
}

pub struct ReliableOut {
    next_seq: u16,
    pending: VecDeque<Pending>,
    queue: VecDeque<Message>,
    srtt_ms: f32,
}

impl Default for ReliableOut {
    fn default() -> Self {
        ReliableOut {
            next_seq: 0,
            pending: VecDeque::new(),
            queue: VecDeque::new(),
            srtt_ms: 150.0,
        }
    }
}

/// True if `seq` lies before `next` (already covered by a cumulative ack).
fn before(seq: u16, next: u16) -> bool {
    let d = next.wrapping_sub(seq);
    d != 0 && d < 0x8000
}

impl ReliableOut {
    /// Queues a message. Returns false if the queue is full (peer stuck).
    pub fn push(&mut self, m: Message) -> bool {
        if self.queue.len() >= MAX_QUEUED {
            return false;
        }
        self.queue.push_back(m);
        true
    }

    fn rto(&self, sends: u32) -> Duration {
        let base = (self.srtt_ms * 2.0 + 20.0).clamp(MIN_RTO_MS, MAX_RTO_MS);
        let backoff = base * 2f32.powi(sends.saturating_sub(1).min(5) as i32);
        Duration::from_millis(backoff.min(MAX_RTO_MS) as u64)
    }

    /// Messages to send now: new ones (window permitting) and due repeats.
    pub fn poll(&mut self, now: Instant) -> Vec<(u16, Message)> {
        let mut out = Vec::new();
        for i in 0..self.pending.len() {
            let rto = self.rto(self.pending[i].sends);
            let p = &mut self.pending[i];
            if now.saturating_duration_since(p.last_sent) >= rto {
                p.last_sent = now;
                p.sends += 1;
                out.push((p.seq, p.msg.clone()));
            }
        }
        while self.pending.len() < usize::from(WINDOW) {
            let Some(msg) = self.queue.pop_front() else {
                break;
            };
            let seq = self.next_seq;
            self.next_seq = self.next_seq.wrapping_add(1);
            out.push((seq, msg.clone()));
            self.pending.push_back(Pending {
                seq,
                msg,
                first_sent: now,
                last_sent: now,
                sends: 1,
            });
        }
        out
    }

    /// Applies an `Ack` from the peer.
    pub fn on_ack(&mut self, next: u16, mask: u32, now: Instant) {
        let mut sample = None;
        self.pending.retain(|p| {
            let ahead = p.seq.wrapping_sub(next).wrapping_sub(1);
            let acked = before(p.seq, next) || (ahead < 32 && mask & (1 << ahead) != 0);
            if acked && p.sends == 1 {
                sample = Some(now.saturating_duration_since(p.first_sent));
            }
            !acked
        });
        if let Some(rtt) = sample {
            let ms = rtt.as_secs_f32() * 1000.0;
            self.srtt_ms = self.srtt_ms * 0.875 + ms * 0.125;
        }
    }

    /// True if a message has waited for its ack longer than [`GIVE_UP`].
    pub fn is_stuck(&self, now: Instant) -> bool {
        self.pending
            .front()
            .is_some_and(|p| now.saturating_duration_since(p.first_sent) >= GIVE_UP)
    }

    /// Messages not yet acknowledged (in flight + queued).
    pub fn unacked(&self) -> usize {
        self.pending.len() + self.queue.len()
    }

    pub fn srtt(&self) -> Duration {
        Duration::from_millis(self.srtt_ms as u64)
    }
}

#[derive(Default)]
pub struct ReliableIn {
    next: u16,
    early: Vec<Option<Message>>, // index = seq - next - 1
}

impl ReliableIn {
    /// Takes message `seq`; returns everything now deliverable, in order.
    pub fn receive(&mut self, seq: u16, msg: Message) -> Vec<Message> {
        if self.early.is_empty() {
            self.early = vec![None; usize::from(WINDOW)];
        }
        if before(seq, self.next) {
            return vec![]; // a repeat of something delivered
        }
        let ahead = seq.wrapping_sub(self.next);
        if ahead >= WINDOW {
            return vec![]; // too far ahead: the sender repeats it later
        }
        if ahead > 0 {
            self.early[usize::from(ahead - 1)] = Some(msg);
            return vec![];
        }
        // Deliver `msg`, then everything that was waiting right behind it.
        // After each step `early[0]` is the slot of the new `next`; shifting
        // the window by one makes `early[i]` mean `next + 1 + i` again.
        let mut out = vec![msg];
        loop {
            self.next = self.next.wrapping_add(1);
            let slot = self.early.remove(0);
            self.early.push(None);
            match slot {
                Some(m) => out.push(m),
                None => break,
            }
        }
        out
    }

    /// The `Ack` to send: (next, mask).
    pub fn ack(&self) -> (u16, u32) {
        let mut mask = 0u32;
        for (i, m) in self.early.iter().take(32).enumerate() {
            if m.is_some() {
                mask |= 1 << i;
            }
        }
        (self.next, mask)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn n(i: u16) -> Message {
        Message::Notice {
            text: format!("m{i}"),
        }
    }

    #[test]
    fn in_order_and_out_of_order_delivery() {
        let mut r = ReliableIn::default();
        assert_eq!(r.receive(1, n(1)), vec![]);
        assert_eq!(r.receive(3, n(3)), vec![]);
        assert_eq!(r.ack(), (0, 0b101));
        assert_eq!(r.receive(0, n(0)), vec![n(0), n(1)]);
        assert_eq!(r.ack(), (2, 0b1));
        assert_eq!(r.receive(0, n(0)), vec![]); // duplicate
        assert_eq!(r.receive(2, n(2)), vec![n(2), n(3)]);
        assert_eq!(r.ack(), (4, 0));
        assert_eq!(r.receive(4 + WINDOW, n(9)), vec![]); // outside the window
        assert_eq!(r.ack(), (4, 0));
    }

    #[test]
    fn sender_resends_until_acked() {
        let t0 = Instant::now();
        let mut s = ReliableOut::default();
        for i in 0..3 {
            s.push(n(i));
        }
        let first = s.poll(t0);
        assert_eq!(first.iter().map(|(q, _)| *q).collect::<Vec<_>>(), [0, 1, 2]);
        assert!(s.poll(t0 + Duration::from_millis(10)).is_empty());
        // message 1 arrived, 0 and 2 not
        s.on_ack(0, 0b1, t0 + Duration::from_millis(50));
        let again = s.poll(t0 + Duration::from_secs(1));
        assert_eq!(again.iter().map(|(q, _)| *q).collect::<Vec<_>>(), [0, 2]);
        s.on_ack(3, 0, t0 + Duration::from_secs(1));
        assert_eq!(s.unacked(), 0);
        assert!(!s.is_stuck(t0 + Duration::from_secs(60)));
    }

    #[test]
    fn window_and_wraparound() {
        let mut t = Instant::now();
        let mut s = ReliableOut::default();
        let mut r = ReliableIn::default();
        let total = 70_000u32; // more than u16 sequence numbers
        let mut pushed = 0u32;
        let mut got = 0u32;
        let mut rounds = 0;
        while pushed < total || s.unacked() > 0 {
            while pushed < total && s.push(n((pushed % 1000) as u16)) {
                pushed += 1;
            }
            rounds += 1;
            assert!(rounds < 10_000);
            let out = s.poll(t);
            assert!(out.len() <= usize::from(WINDOW));
            for (k, (seq, m)) in out.into_iter().enumerate() {
                if k % 7 == 3 {
                    continue; // lose some
                }
                got += r.receive(seq, m).len() as u32;
            }
            let (next, mask) = r.ack();
            t += Duration::from_millis(500);
            s.on_ack(next, mask, t);
        }
        assert_eq!(got, total);
    }

    #[test]
    fn gives_up_and_limits_queue() {
        let t0 = Instant::now();
        let mut s = ReliableOut::default();
        s.push(n(0));
        s.poll(t0);
        assert!(s.is_stuck(t0 + GIVE_UP));
        for _ in 0..MAX_QUEUED {
            assert!(s.push(n(1)));
        }
        assert!(!s.push(n(1)));
    }
}
