import numpy as np
import os

from rlbot.agents.base_agent import BaseAgent, SimpleControllerState
from rlbot.utils.structures.game_data_struct import GameTickPacket

from util import common_values
from util.game_state import GameState
from util.player_data import PlayerData

from agent import Agent as Agent_Base
from obs import AdvancedObs

import math

KICKOFF_CONTROLS = (
        11 * 4 * [SimpleControllerState(throttle=1, boost=True)]
        + 4 * 4 * [SimpleControllerState(throttle=1, boost=True, steer=-1)]
        + 2 * 4 * [SimpleControllerState(throttle=1, jump=True, boost=True)]
        + 1 * 4 * [SimpleControllerState(throttle=1, boost=True)]
        + 1 * 4 * [SimpleControllerState(throttle=1, yaw=0.8, pitch=-0.7, jump=True, boost=True)]
        + 13 * 4 * [SimpleControllerState(throttle=1, pitch=1, boost=True)]
        + 10 * 4 * [SimpleControllerState(throttle=1, roll=1, pitch=0.5)]
)

KICKOFF_NUMPY = np.array([
    [scs.throttle, scs.steer, scs.pitch, scs.yaw, scs.roll, scs.jump, scs.boost, scs.handbrake]
    for scs in KICKOFF_CONTROLS
])

class RLGymPPOBot(BaseAgent):
    def __init__(self, name, team, index):
        super().__init__(name, team, index)

        self.base_agent = Agent_Base()
        self.base_obs_builder = AdvancedObs()

        self.tick_skip = 8
        self.game_state: GameState = None
        self.controls = SimpleControllerState()
        self.action = None
        self.update_action = True
        self.ticks = 8
        self.prev_time = 7

        # Kickoff logic state
        self.kickoff_index = -1

        print('====================================')
        print('Make sure your FPS is at 120, 240, or 360!')
        print('====================================')

    def is_hot_reload_enabled(self):
        return True

    def initialize_agent(self):
        self.game_state = GameState(self.get_field_info())
        self.update_action = True
        self.ticks = self.tick_skip
        self.controls = SimpleControllerState()
        self.action = np.zeros(8)
        self.kickoff_index = -1

    def get_output(self, packet: GameTickPacket) -> SimpleControllerState:
        cur_time = packet.game_info.seconds_elapsed
        delta = cur_time - self.prev_time
        self.prev_time = cur_time

        ticks_elapsed = round(delta * 120)
        self.ticks += ticks_elapsed
        self.game_state.decode(packet, ticks_elapsed)

        # --- Begin Nexto-style kickoff logic ---
        # Kickoff logic disabled -- removed hardcoded sequence
        if True:
            if self.kickoff_index >= 0:
                self.kickoff_index += round(ticks_elapsed)
            elif self.kickoff_index == -1:
                is_kickoff_taker = False
                ball_pos = np.array([packet.game_ball.physics.location.x, packet.game_ball.physics.location.y])
                positions = np.array([[car.physics.location.x, car.physics.location.y]
                                      for car in packet.game_cars[:packet.num_cars]])
                distances = np.linalg.norm(positions - ball_pos, axis=1)
                if abs(distances.min() - distances[self.index]) <= 10:
                    is_kickoff_taker = True
                    indices = np.argsort(distances)
                    for index in indices:
                        if abs(distances[index] - distances[self.index]) <= 10 \
                                and packet.game_cars[index].team == self.team \
                                and index != self.index:
                            if self.team == 0:
                                is_left = positions[index, 0] < positions[self.index, 0]
                            else:
                                is_left = positions[index, 0] > positions[self.index, 0]
                            if not is_left:
                                is_kickoff_taker = False  # Left goes

                self.kickoff_index = 0 if is_kickoff_taker else -2

            # Only do kickoff actions while the ball is at center (y==0) and we are still in the kickoff sequence
            if 0 <= self.kickoff_index < len(KICKOFF_NUMPY) and packet.game_ball.physics.location.y == 0:
                action = KICKOFF_NUMPY[self.kickoff_index]
                self.action = action
                self.update_controls(self.action)
                # If we've finished the kickoff sequence, give back control to the bot
                if self.kickoff_index >= len(KICKOFF_NUMPY) - 1:
                    self.kickoff_index = -2  # Mark as done, so bot regains control
            else:
                # If not doing kickoff actions, let the bot take over
                if self.kickoff_index < 0:
                    if self.update_action:
                        self.update_action = False
                        player = self.game_state.players[self.index]

                        active_obs_builder = self.base_obs_builder
                        active_agent = self.base_agent

                        obs = active_obs_builder.build_obs(player, self.game_state, self.action)
                        self.action = active_agent.act(obs)

                    if self.ticks >= self.tick_skip - 1:
                        self.update_controls(self.action)

                    if self.ticks >= self.tick_skip:
                        self.ticks = 0
                        self.update_action = True
        else:
            self.kickoff_index = -1
            # Normal bot logic when not in kickoff
            if self.update_action:
                self.update_action = False
                player = self.game_state.players[self.index]

                active_obs_builder = self.base_obs_builder
                active_agent = self.base_agent

                obs = active_obs_builder.build_obs(player, self.game_state, self.action)
                self.action = active_agent.act(obs)

            if self.ticks >= self.tick_skip - 1:
                self.update_controls(self.action)

            if self.ticks >= self.tick_skip:
                self.ticks = 0
                self.update_action = True

        return self.controls

    def update_controls(self, action):
        self.controls.throttle = action[0]
        self.controls.steer = action[1]
        self.controls.pitch = action[2]
        self.controls.yaw = action[3]
        self.controls.roll = action[4]
        self.controls.jump = action[5] > 0
        self.controls.boost = action[6] > 0
        self.controls.handbrake = action[7] > 0
