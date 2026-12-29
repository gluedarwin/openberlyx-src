// SPDX-License-Identifier: GPL-2.0-only
// Adapted for OB from ConnMan src/service.c. See docs/NOTICES.md.
#include <stddef.h>
#include <stdbool.h>
/*
 *
 *  Connection Manager
 *
 *  Copyright (C) 2007-2012  Intel Corporation. All rights reserved.
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 2 as
 *  published by the Free Software Foundation.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program; if not, write to the Free Software
 *  Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA  02110-1301  USA
 *
 */
enum connman_service_state {
    CONNMAN_SERVICE_STATE_UNKNOWN,
    CONNMAN_SERVICE_STATE_IDLE,
    CONNMAN_SERVICE_STATE_ASSOCIATION,
    CONNMAN_SERVICE_STATE_CONFIGURATION,
    CONNMAN_SERVICE_STATE_READY,
    CONNMAN_SERVICE_STATE_ONLINE,
    CONNMAN_SERVICE_STATE_DISCONNECT,
    CONNMAN_SERVICE_STATE_FAILURE
};
static const char *state2string(enum connman_service_state state) {
    switch (state) {
    case CONNMAN_SERVICE_STATE_UNKNOWN:
        break;
    case CONNMAN_SERVICE_STATE_IDLE:
        return "idle";
    case CONNMAN_SERVICE_STATE_ASSOCIATION:
        return "association";
    case CONNMAN_SERVICE_STATE_CONFIGURATION:
        return "configuration";
    case CONNMAN_SERVICE_STATE_READY:
        return "ready";
    case CONNMAN_SERVICE_STATE_ONLINE:
        return "online";
    case CONNMAN_SERVICE_STATE_DISCONNECT:
        return "disconnect";
    case CONNMAN_SERVICE_STATE_FAILURE:
        return "failure";
    }

    return NULL;
}

static bool is_connected_state(enum connman_service_state state) {
    switch (state) {
    case CONNMAN_SERVICE_STATE_UNKNOWN:
    case CONNMAN_SERVICE_STATE_IDLE:
    case CONNMAN_SERVICE_STATE_ASSOCIATION:
    case CONNMAN_SERVICE_STATE_CONFIGURATION:
    case CONNMAN_SERVICE_STATE_DISCONNECT:
    case CONNMAN_SERVICE_STATE_FAILURE:
        break;
    case CONNMAN_SERVICE_STATE_READY:
    case CONNMAN_SERVICE_STATE_ONLINE:
        return true;
    }

    return false;
}
