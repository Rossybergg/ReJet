/* Based on ReJet (https://github.com/Rossybergg/ReJet). HUD and menu designs by the ReJet project.
 * This code is GPL-3.0 with additional terms (LICENSE-ADDITIONAL-TERMS.md): keep this notice. ReJet's artwork,
 * and its designs recreated other than through this code, are not open source (ASSETS-LICENSE.md). */

/* The cassette of the New Game tile as shapes, so it is sharp at any size and its reels can turn: Now Loading (menu.c) and
 * the setup window (setup.c) draw it. The points are its picture's (title_icon_new.png) at twice the size. */
#pragma once

static const float TAPE_BODY[] = {72, 335, 100, 294, 835, 180, 869, 210, 952, 670, 925, 716, 190, 841, 152, 812};
static const float TAPE_WINDOW[] = {151, 389, 202, 327, 756, 242, 824, 284, 872, 548, 845, 583, 234, 687, 198, 662};
static const float TAPE_THROUGH[] = {173, 412, 224, 350, 757, 266, 829, 312, 872, 548, 845, 583, 236, 670, 211, 653};
static const float TAPE_LABEL[] = {183, 492, 229, 440, 764, 355, 826, 384, 856, 541, 838, 568, 237, 670, 211, 653};
static const float TAPE_PLAY[] = {469, 450, 582, 496, 491, 577};
static const float TAPE_REEL[2][2] = {{331, 526}, {698, 466}};
static const float TAPE_HOLE[7][3] = {{818, 228, 16}, {137, 334, 16}, {366, 759, 15}, {448, 739, 14}, {547, 677, 17}, {663, 703, 14}, {745, 697, 15}};
static const float TAPE_EDGE[8][5] = { /* the edge of its side, and the join of its thicker foot: from, to, how wide */
    {114, 299, 91, 333, 6}, {91, 333, 169, 806, 6}, {169, 806, 193, 825, 5}, {193, 825, 291, 808, 4},
    {305, 673, 291, 810, 12}, {774, 595, 830, 716, 14}, {830, 716, 925, 701, 4}, {0, 0, 0, 0, 0}};
/* A reel's six teeth: four points each, by angle and reach. */
static const float TAPE_TOOTH_AT[4] = {-0.30f, -0.17f, 0.17f, 0.30f}, TAPE_TOOTH_REACH[4] = {33, 48, 48, 33};
