/*
 * opcodes.h - the game functions' opcodes, as OpenMW's compiler numbers
 * them (third_party/openmw/components/compiler/opcodes.hpp; in segment 5,
 * or in 3, OP3_, for those that take more arguments or fewer).
 * tests/host/test_scriptvm.cpp checks each against it.
 */
#ifndef GUAR_SCRIPT_OPCODES_H
#define GUAR_SCRIPT_OPCODES_H

#define OP_ADD_ITEM                    0x2000076 /* Container */
#define OP_ADD_ITEM_EXPLICIT           0x2000077
#define OP_GET_ITEM_COUNT              0x2000078
#define OP_GET_ITEM_COUNT_EXPLICIT     0x2000079
#define OP_REMOVE_ITEM                 0x200007a
#define OP_REMOVE_ITEM_EXPLICIT        0x200007b
#define OP_COC                         0x2000026 /* Cell */
#define OP_COE                         0x2000226
#define OP_TOGGLE_COLLISION            0x2000130 /* Control */
#define OP_CELL_CHANGED                0x2000000 /* Cell */
#define OP_GET_INTERIOR                0x2000131
#define OP_GET_PC_CELL                 0x2000136
#define OP_GET_JOURNAL_INDEX           0x2000135 /* Dialogue */
#define OP_SET_JOURNAL_INDEX           0x2000134
#define OP_JOURNAL                     0x2000133
#define OP_JOURNAL_EXPLICIT            0x200030b
#define OP_ADD_TOPIC                   0x200013a
#define OP_GOODBYE                     0x2000152
#define OP_FORCE_GREETING              0x200014f
#define OP_FORCE_GREETING_EXPLICIT     0x2000150
#define OP_CLEAR_INFO_ACTOR            0x2000245
#define OP_CLEAR_INFO_ACTOR_EXPLICIT   0x2000246
#define OP_GET_DISPOSITION             0x20001a6 /* Stats */
#define OP_GET_DISPOSITION_EXPLICIT    0x20001a7
#define OP_SET_DISPOSITION             0x20001a4
#define OP_SET_DISPOSITION_EXPLICIT    0x20001a5
#define OP_MOD_DISPOSITION             0x200014d
#define OP_MOD_DISPOSITION_EXPLICIT    0x200014e
#define OP_GET_BUTTON_PRESSED          0x2000137 /* Gui */
#define OP_ON_ACTIVATE                 0x200000d /* Misc */
#define OP_ON_ACTIVATE_EXPLICIT        0x2000306
#define OP_MENU_MODE                   0x2000311
#define OP_RANDOM                      0x2000312
#define OP_SCRIPT_RUNNING              0x2000313
#define OP_START_SCRIPT                0x2000314
#define OP_STOP_SCRIPT                 0x2000315
#define OP_GET_SECONDS_PASSED          0x2000316
#define OP_ENABLE                      0x2000317
#define OP_DISABLE                     0x2000318
#define OP_GET_DISABLED                0x2000319
#define OP_ENABLE_EXPLICIT             0x200031a
#define OP_DISABLE_EXPLICIT            0x200031b
#define OP_GET_DISABLED_EXPLICIT       0x200031c
#define OP_START_SCRIPT_EXPLICIT       0x200031d
#define OP_GET_POS                     0x2000190 /* Transformation */
#define OP_GET_POS_EXPLICIT            0x2000191
#define OP_GET_ANGLE                   0x200016a
#define OP_GET_ANGLE_EXPLICIT          0x200016b
#define OP_GET_STARTING_POS            0x2000194
#define OP_GET_STARTING_POS_EXPLICIT   0x2000195
#define OP_GET_STARTING_ANGLE          0x2000210
#define OP_GET_STARTING_ANGLE_EXPLICIT 0x2000211
#define OP_SET_SCALE                   0x2000164
#define OP_SET_SCALE_EXPLICIT          0x2000165
#define OP_SET_ANGLE                   0x2000166
#define OP_SET_ANGLE_EXPLICIT          0x2000167
#define OP_GET_SCALE                   0x2000168
#define OP_GET_SCALE_EXPLICIT          0x2000169
#define OP_SET_POS                     0x2000192
#define OP_SET_POS_EXPLICIT            0x2000193
#define OP_POSITION                    0x2000196
#define OP_POSITION_EXPLICIT           0x2000197
#define OP_POSITION_CELL               0x2000198
#define OP_POSITION_CELL_EXPLICIT      0x2000199
#define OP_MOD_SCALE                   0x20001e3
#define OP_MOD_SCALE_EXPLICIT          0x20001e4
#define OP_ROTATE                      0x20001ff
#define OP_ROTATE_EXPLICIT             0x2000200
#define OP_SET_AT_START                0x2000203
#define OP_SET_AT_START_EXPLICIT       0x2000204
#define OP_MOVE                        0x2000206
#define OP_MOVE_EXPLICIT               0x2000207
#define OP_MOVE_WORLD                  0x2000208
#define OP_MOVE_WORLD_EXPLICIT         0x2000209
#define OP_GET_DISTANCE                0x200031e
#define OP_GET_DISTANCE_EXPLICIT       0x200031f

#define OP3_CHOICE                         0x2000a /* Dialogue */
#define OP3_AI_TRAVEL                      0x20000 /* Ai */
#define OP3_AI_TRAVEL_EXPLICIT             0x20001
#define OP3_AI_ESCORT                      0x20002
#define OP3_AI_ESCORT_EXPLICIT             0x20003
#define OP3_AI_WANDER                      0x20010
#define OP3_AI_WANDER_EXPLICIT             0x20011
#define OP3_AI_ESCORT_CELL                 0x20020
#define OP3_AI_ESCORT_CELL_EXPLICIT        0x20021
#define OP3_AI_FOLLOW                      0x20022
#define OP3_AI_FOLLOW_EXPLICIT             0x20023
#define OP3_AI_FOLLOW_CELL                 0x20024
#define OP3_AI_FOLLOW_CELL_EXPLICIT        0x20025
#define OP_GET_AI_PACKAGE_DONE             0x200007c
#define OP_GET_AI_PACKAGE_DONE_EXPLICIT    0x200007d
#define OP_SET_HELLO                       0x200015c
#define OP_SET_HELLO_EXPLICIT              0x200015d
#define OP_GET_CURRENT_AI_PACKAGE          0x20001ef
#define OP_GET_CURRENT_AI_PACKAGE_EXPLICIT 0x20001f0

#endif
