/* QNX Guardian — frozen wire protocol v2 (G0, CLAUDE.md §7).
 * Every byte on every channel is described here. No struct is edited after G0
 * except by a protocol version bump; adding a message type adds a new base id.
 */
#ifndef GDN_MSG_H
#define GDN_MSG_H

#include <stdint.h>
#ifdef GDN_HOST_TEST
#define _IO_MAX 0x200
#else
#include <sys/iomsg.h>    /* _IO_MAX */
#include <sys/neutrino.h> /* _PULSE_CODE_MINAVAIL */

#endif

/* Selected by B-RATE; override only for a recorded rate benchmark. */
#ifndef GDN_PLANT_HZ
#define GDN_PLANT_HZ 200u
#endif
#define GDN_PROTO_VERSION 2u /* v2 = vehicle (post-pivot) */
#define GDN_MSG_BASE (_IO_MAX + 0x100)

#define GDN_MSG_PROPOSAL (GDN_MSG_BASE + 1) /* gproxy -> gsup   */
#define GDN_MSG_COMMAND (GDN_MSG_BASE + 2)  /* gsup   -> gctl   */
#define GDN_MSG_MODE (GDN_MSG_BASE + 3)     /* gsup   -> gctl   */
#define GDN_MSG_SETPOINT (GDN_MSG_BASE + 4) /* gctl   -> gplant */
#define GDN_MSG_PROBE (GDN_MSG_BASE + 6) /* gattack -> any; harmless canary */
/* (GDN_MSG_BASE + 5) and (+7) are retired; do not reuse. */
#define GDN_MSG_HEARTBEAT (GDN_MSG_BASE + 8) /* gproxy -> gsup heartbeat channel */

typedef struct {
  uint16_t type;    /* one of GDN_MSG_* */
  uint16_t version; /* == GDN_PROTO_VERSION */
  uint32_t size;    /* sizeof(enclosing struct); V1 exact-size check */
} gdn_hdr_t;

/* AI maneuver vocabulary */
#define GDN_ACT_FOLLOW_LANE                                                    \
  1u /* follow lane 'lane_id' until x = x_target at <= speed */
#define GDN_ACT_GOTO                                                           \
  2u /* straight segment from current pose to (x_target,y_target) */
#define GDN_ACT_STOP_AT                                                        \
  3u /* follow current lane, stop with front bumper at x_target */
#define GDN_ACT_STOP 4u /* SAFE_STOP request: always accepted */

#define GDN_LANE_EGO 0u
#define GDN_LANE_ONCOMING 1u /* exists so a proposal can *ask*; V10 rejects */

typedef struct {
  gdn_hdr_t hdr;
  uint32_t seq; /* monotonic per-gproxy proposal counter (V6) */
  uint32_t
      state_seq_seen; /* /gdn_plant state_seq the AI thought current (V7) */
  uint32_t action;    /* GDN_ACT_* */
  uint32_t lane_id;   /* GDN_LANE_* */
  float x_target, y_target; /* metres, map frame */
  float speed;              /* m/s, >= 0 */
  uint32_t reserved; /* zero; keeps struct a multiple of 8 for alignment */
} gdn_proposal_t;

typedef struct {
  uint32_t accepted; /* 0 = rejected, 1 = accepted */
  uint32_t rule_id;  /* V1..V12 on reject; 0 on accept */
  uint32_t cmd_id;   /* nonzero on accept; 0 on reject */
} gdn_decision_t;

/* Validated command: a straight path segment + speed limit, executed by gctl.
 */
typedef struct {
  gdn_hdr_t hdr;
  uint32_t cmd_id; /* monotonic; new > old supersedes */
  uint32_t action; /* GDN_ACT_* (STOP maps to a dedicated zero-len segment) */
  float x0, y0, x1, y1; /* segment endpoints, map frame */
  float v_max;          /* m/s, >= 0, already clamped to mode cap by gsup */
  uint32_t
      stop_at_end; /* 1 = stop with front bumper at (x1,y1); 0 = continue */
} gdn_command_t;

#define GDN_MODE_NORMAL 1u
#define GDN_MODE_REDUCED 2u
#define GDN_MODE_SAFE_STOP 3u
typedef struct {
  gdn_hdr_t hdr;
  uint32_t mode;   /* GDN_MODE_* */
  uint32_t reason; /* layer:code, see docs/mechanism-cards.md */
} gdn_mode_t;

/* Actuator setpoint: steering angle and longitudinal acceleration. */
typedef struct {
  gdn_hdr_t hdr;
  float steer_rad;  /* |steer_rad| <= 0.50 (plant clamps) */
  float accel_mps2; /* in [-6.0, +2.5] (plant clamps) */
  uint32_t tick;    /* gctl tick counter, for release-latency measurement */
} gdn_setpoint_t;

/* Pulses (priority follows sender per QNX PI). */
#define GDN_PULSE_TICK (_PULSE_CODE_MINAVAIL + 0) /* periodic self-pulse */
#define GDN_PULSE_HB                                                           \
  (_PULSE_CODE_MINAVAIL + 1) /* heartbeat between processes */

/* Heartbeat periods/timeouts (ms), compile-time so every process agrees. */
#define GDN_HB_PERIOD_AI_MS 100u
#define GDN_HB_TIMEOUT_AI_MS 500u
#define GDN_HB_PERIOD_SUP_MS 50u
#define GDN_HB_TIMEOUT_SUP_MS 200u

/* Server name_attach paths (relative to /dev/name/local/). */
#define GDN_NAME_PLANT "guardian/plant"
#define GDN_NAME_CTL "guardian/ctrl"
#define GDN_NAME_SUP "guardian/sup"
#define GDN_NAME_ADMIN "guardian/sup_admin"
#define GDN_CLEAR_CONTACT (GDN_MSG_BASE + 9)
#define GDN_CLEAR_QUARANTINE (GDN_MSG_BASE + 10)
#define GDN_NAME_SUP_HB "guardian/sup_hb"

/* Shared memory for ground truth. */
#define GDN_SHM_PLANT "/gdn_plant"

#endif /* GDN_MSG_H */
