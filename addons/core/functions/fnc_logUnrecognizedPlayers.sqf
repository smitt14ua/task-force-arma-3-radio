#include "script_component.hpp"

/*
  Name: TFAR_fnc_logUnrecognizedPlayers

  Author: Smith
    Writes players this client doesn't recognize properly to the RPT, once per unit (see TFAR_fnc_getPlayerName).
    A unit is only logged if two checks in a row find it: identities arrive late at mission start and after respawn.

  Arguments:
    None

  Return Value:
    None

  Example:
    call TFAR_fnc_logUnrecognizedPlayers;

  Public: No
*/

private _allPlayers = allPlayers;

//In allPlayers, but isPlayer or name don't work
private _suspects = _allPlayers select {
    alive _x && {!isPlayer _x || {(name _x) select [0, 6] == "Error:"}}
};
//Not in allPlayers, but a player or a unit whose player has sent us his name (also an AI left behind by a player who left)
_suspects append ((allUnits - _allPlayers) select {
    alive _x && {isPlayer _x || {!(_x isNil QGVAR(aliveName))}}
});

{
    if (_x in GVAR(unrecognizedPlayers) && {!(_x getVariable [QGVAR(unrecognizedLogged), false])}) then {
        _x setVariable [QGVAR(unrecognizedLogged), true];
        diag_log text format [
            "[TFAR] Player not recognized by this client: unit=%1 netId=%2 isPlayer=%3 inAllPlayers=%4 name='%5' broadcast name='%6' distance=%7",
            _x, netId _x, isPlayer _x, _x in _allPlayers, name _x, _x getVariable [QGVAR(aliveName), ""],
            round (TFAR_currentUnit distance _x)
        ];
    };
} forEach _suspects;

GVAR(unrecognizedPlayers) = _suspects;
