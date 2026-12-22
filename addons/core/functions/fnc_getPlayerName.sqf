#include "script_component.hpp"

/*
  Name: TFAR_fnc_getPlayerName

  Author: Smith
    Returns the name the plugin knows a player by (spectators aside, see TFAR_spectatorName).
    Sometimes a client doesn't recognize one other player for the whole game: isPlayer is false and name returns
    "Error: No unit" (issue #1096). His position then never reached the plugin, so that client couldn't hear him.
    For such a player the name he broadcasts himself (TFAR_fnc_sendFrequencyInfo) is used.

  Arguments:
    the player's unit <OBJECT>

  Return Value:
    name <STRING>

  Example:
    _unit call TFAR_fnc_getPlayerName;

  Public: No
*/

private _apiName = _this getVariable "TFAR_unitName";
if (!isNil "_apiName") exitWith {_apiName};

private _name = name _this;
if (isPlayer _this && {_name isNotEqualTo ""} && {_name select [0, 6] != "Error:"}) exitWith {_name};

_this getVariable [QGVAR(aliveName), _name]
