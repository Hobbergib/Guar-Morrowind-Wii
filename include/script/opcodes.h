/*
 * opcodes.h - the game functions' opcodes, as OpenMW's compiler numbers
 * them (third_party/openmw/components/compiler/opcodes.hpp; all in
 * segment 5). tests/host/test_scriptvm.cpp checks each against it.
 */
#ifndef GUAR_SCRIPT_OPCODES_H
#define GUAR_SCRIPT_OPCODES_H

#define OP_CELL_CHANGED                0x2000000 /* Cell */
#define OP_GET_JOURNAL_INDEX           0x2000135 /* Dialogue */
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
#define OP_GET_DISTANCE                0x200031e
#define OP_GET_DISTANCE_EXPLICIT       0x200031f

#endif
