#include "script_component.hpp"

/*
  Name: TFAR_fnc_sendFrequencyInfo

  Author: NKey
    Notifies the plugin about the radios currently being used by the player and various settings active on the radio.

  Arguments:
    None

  Return Value:
    None

  Example:
    call TFAR_fnc_sendFrequencyInfo;

  Public: Yes
*/

if (getClientStateNumber != 10) exitWith {"BI HAS CRAPPY WEIRD BUGS U KNOW! (Keeps PFH from firing after server disconnect)"};

private _timeSinceLastUpdate = diag_tickTime - (GVAR(VehicleConfigCacheNamespace) getVariable "lastRadioSettingUpdate");
private _lastExec = diag_tickTime - (GVAR(VehicleConfigCacheNamespace) getVariable "TFAR_fnc_sendFrequencyInfo_lastExec");

//Only call every 2 seconds if we had no update to our Radio settings for longer than 5 seconds.
if (_timeSinceLastUpdate > 5 && _lastExec < 2) exitWith {};

PROFCONTEXT_LOGTRAP(FreqInfoTrap,TFAR_fnc_sendFrequencyInfo);

GVAR(VehicleConfigCacheNamespace) setVariable ["TFAR_fnc_sendFrequencyInfo_lastExec",diag_tickTime];

// send frequencies
private _freq = ["No_SW_Radio"];
private _freq_lr = ["No_LR_Radio"];
//[frequency, entry] of the selected channels and of the additional channels, see the size limit below
private _swEntries = [[], []];
private _lrEntries = [[], []];

private _isolated_and_inside = TFAR_currentUnit call TFAR_fnc_vehicleIsIsolatedAndInside;
private _depth = TFAR_currentUnit call TFAR_fnc_eyeDepth;
private _can_speak = [_isolated_and_inside, _depth] call TFAR_fnc_canSpeak;
private _currentUnitIsRemote = TFAR_currentUnit != player;

private _swRadios = TFAR_currentUnit call TFAR_fnc_radiosList; //Calling haveSWRadio and radiosList will iterate players inventory twice == bad performance. (reference to old code)

//Radios in spectator are disabled because of bug in CBA/ACE that disables CBA keybinds in spectator, doesn't make sense to have radios if you can't configure

if (((count _swRadios > 0) || _currentUnitIsRemote) && {[TFAR_currentUnit, _isolated_and_inside, _can_speak, _depth] call TFAR_fnc_canUseSWRadio} && {!(TFAR_currentUnit getVariable ["TFAR_forceSpectator", false])}) then {
    _freq = [];
    private _playerRadios = [];
    if (_currentUnitIsRemote) then {
        _playerRadios = player call TFAR_fnc_radiosList;
        _swRadios = _swRadios + _playerRadios;
    };
    {
        private _settings = _x call TFAR_fnc_getSwSettings; //Read power/speaker state directly instead of through separate getters
        if (!isNil "_settings" && {_settings param [POWER_OFFSET, true]}) then {
            if (!(_settings param [TFAR_SW_SPEAKER_OFFSET, false]) //If speakers are enabled we will not have it on our headset at the same time... I think...
                or {(_currentUnitIsRemote) and {_x in _playerRadios}} //When remote controlling a unit.. Still hear your original Radios
            ) then {
                private _radioId = _x;
                {
                    _x params ["_frequency", "_volume", "_stereo"];
                    (_swEntries select (_forEachIndex min 1)) pushBack [_frequency, format ["%1|%2|%3|%4", _frequency, _volume, _stereo, _radioId]];
                } forEach (_x call TFAR_fnc_getRadioChannelSettings);
            };
        };
    } forEach _swRadios;
};

private _lrRadios = TFAR_currentUnit call TFAR_fnc_lrRadiosList; //Calling haveLRRadio would call lrRadiosList anyway (reference to old code)

if (((count _lrRadios > 0) || _currentUnitIsRemote) && {[TFAR_currentUnit, _isolated_and_inside, _depth] call TFAR_fnc_canUseLRRadio} && {!(TFAR_currentUnit getVariable ["TFAR_forceSpectator", false])}) then {
    _freq_lr = [];
    private _playerRadios = [];
    if (_currentUnitIsRemote) then {
        //lrRadiosList already includes the player's radios while remote controlling
        _playerRadios = player call TFAR_fnc_lrRadiosList;
    };
    {
        private _settings = _x call TFAR_fnc_getLrSettings; //Read power/speaker state directly instead of through separate getters
        if (!isNil "_settings" && {_settings param [POWER_OFFSET, true]}) then {
            if (!(_settings param [TFAR_LR_SPEAKER_OFFSET, false])
                || {_currentUnitIsRemote && {_x in _playerRadios}} //When remote controlling a unit.. Still hear your original Radios
            ) then {
                private _radioType = typeOf (_x select 0);
                {
                    _x params ["_frequency", "_volume", "_stereo"];
                    (_lrEntries select (_forEachIndex min 1)) pushBack [_frequency, format ["%1|%2|%3|%4", _frequency, _volume, _stereo, _radioType]];
                } forEach (_x call TFAR_fnc_getRadioChannelSettings);
            };
        };
    } forEach _lrRadios;
};
private _alive = alive TFAR_currentUnit;

//The plugin renames our TeamSpeak client to this name, so it has to be the name the other clients send our POS with
//(TFAR_fnc_processPlayerPositions): taken from player, also while remote controlling a unit.
//Cache the name while alive: a dead unit's name isn't usable, and profileName lacks the " (2)" Arma adds to duplicate names.
private _nickname = if (alive player) then {
    private _name = name player;
    //Broadcast (once per unit and name): clients that don't recognize us use it, see TFAR_fnc_getPlayerName
    if ([player, _name] isNotEqualTo (missionNamespace getVariable [QGVAR(broadcastName), []])) then {
        GVAR(broadcastName) = [player, _name];
        player setVariable [QGVAR(aliveName), _name, true];
    };
    _name
} else {
    player getVariable [QGVAR(aliveName), profileName]
};
_nickname = player getVariable ["TFAR_unitName", _nickname];
if (player getVariable ["TFAR_forceSpectator", false]) then {
    _nickname = player getVariable ["TFAR_spectatorName", _nickname];
};

private _globalVolume = TFAR_currentUnit getVariable ["tf_globalVolume",1.0];//used API variable. Don't change

//smaller value == bigger range
private _receivingDistanceMultiplicator = (TFAR_currentUnit getVariable ["tf_receivingDistanceMultiplicator",1.0]) * (1/TFAR_globalRadioRangeCoef);

private _fnc_buildRequest = {format["FREQ	%1	%2	%3	%4	%5	%6	%7	%8	%9	%10~",//#TODO reorder
    _freq, _freq_lr,
    _alive,
    TF_speak_volume_meters min TF_max_voice_volume,
    _nickname, waves, TF_terrain_interception_coefficient, _globalVolume, _receivingDistanceMultiplicator, TF_speakerDistance]};

//The plugin keeps one entry per frequency (the last one) and the extension drops messages over 2040 bytes.
//Send each frequency once, selected channels before additional channels, and stop adding entries when full.
//An entry takes its length plus 2 quotes and a comma in the formatted array.
private _remaining = 2040 - count (call _fnc_buildRequest);
private _seenFrequencies = [createHashMap, createHashMap];
{
    _x params ["_target", "_entries", "_seen"];
    {
        _x params ["_frequency", "_entry"];
        private _size = count _entry + 3;
        if (!(_frequency in _seen) && {_size <= _remaining}) then {
            _seen set [_frequency, true];
            _target pushBack _entry;
            _remaining = _remaining - _size;
        };
    } forEach _entries;
} forEach [
    [_freq, _swEntries select 0, _seenFrequencies select 0],
    [_freq_lr, _lrEntries select 0, _seenFrequencies select 1],
    [_freq, _swEntries select 1, _seenFrequencies select 0],
    [_freq_lr, _lrEntries select 1, _seenFrequencies select 1]
];

//Async call will always return "OK"
"task_force_radio_pipe" callExtension (call _fnc_buildRequest);
