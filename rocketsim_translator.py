import math
import numpy as np
from typing import List

# RocketSim -> RLBot Translator
# ============================================================
# Install Python bindings first:
#   pip install pyrocketsim
# or
#   pip install rocketsim
#
# Usage:
#   from rocketsim_translator import RocketSimTranslator
#   translator = RocketSimTranslator(bot)
#   controls = translator.tick(arena, car.id, ticks_elapsed=1)
# ============================================================

class DummyFieldInfo:
    """Minimal stand-in for RLBot FieldInfoPacket."""
    def __init__(self, num_boosts: int = 34):
        self.num_boosts = num_boosts
        self.boost_pads = []

class RocketSimTranslator:
    def __init__(self, bot):
        self.bot = bot
        self.ticks = getattr(bot, 'tick_skip', 8)

    @staticmethod
    def _clamp(v, lo, hi):
        return max(lo, min(hi, v))

    @staticmethod
    def rotmat_to_euler(fwd, left, up):
        """Extract (pitch, yaw, roll) from RocketSim RotMat."""
        pitch = math.asin(RocketSimTranslator._clamp(fwd[2], -1.0, 1.0))
        yaw   = math.atan2(fwd[1], fwd[0])
        cp    = math.cos(pitch)
        if abs(cp) > 1e-6:
            roll = math.atan2(-left[2], up[2])
        else:
            roll = 0.0
        return pitch, yaw, roll

    def _set_physics(self, obj, pos, vel, ang_vel, rot_fwd, rot_left, rot_up):
        """Fill a PhysicsObject from RocketSim vectors."""
        obj.position[:] = [pos.x, pos.y, pos.z]
        obj.linear_velocity[:] = [vel.x, vel.y, vel.z]
        obj.angular_velocity[:] = [ang_vel.x, ang_vel.y, ang_vel.z]
        p, y, r = self.rotmat_to_euler(
            [rot_fwd.x, rot_fwd.y, rot_fwd.z],
            [rot_left.x, rot_left.y, rot_left.z],
            [rot_up.x, rot_up.y, rot_up.z],
        )
        obj._euler_angles[:] = [p, y, r]
        obj._has_computed_rot_mtx = False

    def _fill_game_state(self, arena, bot_car_id: int, ticks_elapsed: int):
        gs = self.bot.game_state

        # --- Ball ---
        bs = arena.ball.get_state()
        self._set_physics(
            gs.ball,
            bs.pos, bs.vel, bs.ang_vel,
            bs.rot_mat.forward, bs.rot_mat.left, bs.rot_mat.up
        )
        gs.inverted_ball.invert(gs.ball)

        # --- Boost Pads ---
        pads = list(arena.get_boost_pads())
        if len(gs.boost_pads) != len(pads):
            gs.boost_pads = np.zeros(len(pads), dtype=np.float32)
            gs.inverted_boost_pads = np.zeros_like(gs.boost_pads)
            gs.boost_pad_timers = np.zeros(len(pads), dtype=np.float32)
            gs.inverted_boost_pad_timers = np.zeros_like(gs.boost_pad_timers)

        for i, pad in enumerate(pads):
            ps = pad.get_state()
            gs.boost_pads[i] = 1.0 if ps.is_active else 0.0
            gs.boost_pad_timers[i] = 0.0
        gs.inverted_boost_pads[:] = gs.boost_pads[::-1]
        gs.inverted_boost_pad_timers[:] = gs.boost_pad_timers[::-1]

        # --- Cars / Players ---
        rs_cars = list(arena.get_cars())
        rs_cars.sort(key=lambda c: c.id)

        if len(gs._on_ground_ticks) < len(rs_cars):
            gs._on_ground_ticks = np.zeros(max(64, len(rs_cars)))

        gs.players = []
        # Lazy import so this works when copied into any bot folder
        from util.player_data import PlayerData

        for i, car in enumerate(rs_cars):
            cs = car.get_state()
            pd = PlayerData()

            self._set_physics(
                pd.car_data,
                cs.pos, cs.vel, cs.ang_vel,
                cs.rot_mat.forward, cs.rot_mat.left, cs.rot_mat.up
            )
            pd.inverted_car_data.invert(pd.car_data)

            if cs.is_on_ground:
                gs._on_ground_ticks[i] = 0
            else:
                gs._on_ground_ticks[i] += ticks_elapsed

            pd.car_id = i
            pd.team_num = 0 if int(car.team) == 0 else 1
            pd.is_demoed = cs.is_demoed
            pd.on_ground = cs.is_on_ground or gs._on_ground_ticks[i] <= 6
            pd.boost_amount = cs.boost / 100.0

            pd.has_flip = not cs.has_double_jumped
            pd.has_jump = not cs.has_jumped
            pd.has_jumped = cs.has_jumped
            pd.ball_touched = False

            gs.players.append(pd)

        # --- Ball touch emulation ---
        for i, car in enumerate(rs_cars):
            cs = car.get_state()
            if getattr(cs, 'ball_hit_info', None) and cs.ball_hit_info.is_valid:
                gs.players[i].ball_touched = True
                gs.last_touch = i

        return rs_cars

    def tick(self, arena, bot_car_id: int = 0, ticks_elapsed: int = 1):
        self.ticks += ticks_elapsed

        # Lazy-init game_state if the bot hasn't been initialized yet
        if self.bot.game_state is None:
            from util.game_state import GameState
            self.bot.game_state = GameState(DummyFieldInfo(len(arena.get_boost_pads())))
            self.bot.controls = self.bot.controls.__class__()
            self.bot.action = np.zeros(8)
            self.bot.update_action = True
            self.bot.ticks = self.bot.tick_skip

        self._fill_game_state(arena, bot_car_id, ticks_elapsed)

        rs_cars = sorted(arena.get_cars(), key=lambda c: c.id)
        bot_index = None
        for idx, c in enumerate(rs_cars):
            if c.id == bot_car_id:
                bot_index = idx
                break
        if bot_index is None:
            raise ValueError(f"bot_car_id {bot_car_id} not found in arena")

        if self.ticks >= self.bot.tick_skip - 1:
            if self.bot.update_action:
                self.bot.update_action = False
                player = self.bot.game_state.players[bot_index]
                obs = self.bot.base_obs_builder.build_obs(
                    player, self.bot.game_state, self.bot.action
                )
                self.bot.action = self.bot.base_agent.act(obs)

            self.bot.update_controls(self.bot.action)

        if self.ticks >= self.bot.tick_skip:
            self.ticks = 0
            self.bot.update_action = True

        ctrl = self.bot.controls
        try:
            from pyrocketsim import CarControls as RSCtrl
        except ImportError:
            try:
                from rocketsim import CarControls as RSCtrl
            except ImportError:
                class RSCtrl:
                    def __init__(self):
                        self.throttle = self.steer = self.pitch = self.yaw = self.roll = 0.0
                        self.jump = self.boost = self.handbrake = False

        rs = RSCtrl()
        rs.throttle  = float(ctrl.throttle)
        rs.steer     = float(ctrl.steer)
        rs.pitch     = float(ctrl.pitch)
        rs.yaw       = float(ctrl.yaw)
        rs.roll      = float(ctrl.roll)
        rs.jump      = bool(ctrl.jump)
        rs.boost     = bool(ctrl.boost)
        rs.handbrake = bool(ctrl.handbrake)
        return rs
