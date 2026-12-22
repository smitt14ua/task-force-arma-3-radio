#include "script_component.hpp"

/*
  Name: TFAR_fnc_getNearPlayers

  Author: NKey, Garth de Wet (L-H), Dedmen
    returns near players

  Arguments:
    None

  Return Value:
    near players (Contains duplicates) <ARRAY>

  Example:
    call TFAR_fnc_getNearPlayers;

  Public: No
*/

if ((!alive TFAR_currentUnit) && {!(TFAR_currentUnit getVariable ["TFAR_forceSpectator",false])}) exitWith {[]};

private _unitsInPlayerGroup = units TFAR_currentUnit;
//+40 because he won't be updated fast enough when coming into region
private _nearEntities = TFAR_currentUnit nearEntities [["Man", "LandVehicle", "Air", "Ship"], TF_max_voice_volume+40];
private _allUnits = _nearEntities select {_x isKindOf "Man"};
private _nearVehicles = _nearEntities - _allUnits;

//Some missions might have everyone in the same group. In that case we don't want to flood nearPlayers
if (count _unitsInPlayerGroup < 10) then {
    _allUnits append (_unitsInPlayerGroup - _allUnits);
};

_allUnits pushBackUnique TFAR_currentUnit;//Will be duplicate in normal play but in spectator the group units will be missing

{
    _allUnits append (crew _x);
} forEach _nearVehicles;


//We have duplicates in here. But fnc_processPlayerPositions takes care of them.
//isPlayer can be false for a real player, allPlayers still has him (see TFAR_fnc_getPlayerName)
private _allPlayers = allPlayers;
_allUnits select {(alive _x && {isPlayer _x || {_x in _allPlayers}}) || {_x getVariable ["TFAR_forceSpectator",false]}}
