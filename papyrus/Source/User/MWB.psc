Scriptname MWB Native Hidden
{Modern Weapon Behavior: first person weapon actions for weapon mods to call.
Each one plays a clip from the weapon's first person animation folder, when the
behavior allows it, and returns true if it started, false if it was refused
(firing, reloading, aiming, sprinting, equipping, third person...). They are
first person only: in third person they always return False. The weapon needs
the clip in its animation folder; AnimTextData generated with Modern Weapon
Behavior's GunBehavior active is recommended, not required.}

; WPNInspect.hkx. Only from the hip idle; anything the player does cuts it short.
Bool Function Inspect() global native

; WPNAmmoCheck.hkx. Same rules as Inspect. With "Ammo check on every gun" on (MCM),
; a gun without "ammoCheck" shows only the ammo check display, without an animation.
Bool Function AmmoCheck() global native

; WPNSpecialAttack.hkx, played as an attack: refused while firing, reloading or
; in melee until the clip playing allows a new action; starts out of a sprint,
; as melee does. Annotations: weaponFire fires the weapon; weaponSwing then
; hitFrame strikes, as in melee; initiateStart lets fire and reload cut it
; short from there on (without it, it plays to the end); AttackEnd ends it.
; The game keeps one attack state: the clip starts in the firing one, and
; weaponSwing / hitFrame leave it, so a weaponFire after them does nothing.
; Fire first, or put attackState.Enter between the hitFrame and the weaponFire.
Bool Function SpecialAttack() global native

; Arm animations need no function: PlayIdle with an IDLE record whose graph is
; Actors\Character\_1stPerson\Behaviors\RootBehavior.hkx, whose event is
; dyn_MWB_LeftArm, dyn_MWB_LeftArmLocked, dyn_MWB_RightArm or dyn_MWB_RightArmLocked
; (or the WithCamera ones, dyn_MWB_LeftArmWithCamera[Locked] and
; dyn_MWB_RightArmWithCamera[Locked], which move the view with the animation's
; camera too), and whose animation file is the .hkx to play on that arm (any
; folder, no AnimTextData). The Locked ones hold the weapon still while they play. One at a
; time: the graph refuses another until the arm is back on the weapon.
; StopArmAnimation blends a playing one back to the weapon right away.
Bool Function StopArmAnimation() global native

; Changes the weapon in the player's hands to the next mode of the
; "weaponModeSwitch" in its Modern Weapon Behavior .json entry, in order, skipping
; the ones whose "when" does not hold. Works in first and third person. Where the
; entry's "animation" is on, it plays WPNSwitchWeaponMode.hkx and the switch comes on
; its MWB_SwitchWeaponMode annotation or, without one, at its end; cut short, it does
; not switch. Where it is off, the switch is instant, at most once per second. True
; when the switch started. The mode is kept in the save.
Bool Function SwitchWeaponMode() global native

; When the weapon changes mode, with or without an animation, this event goes to
; whoever asked for it:
;   RegisterForExternalEvent("MWB_WeaponModeSwitched", "OnSwitched")
;   Function OnSwitched(Weapon akWeapon, String asFrom, String asTo, Int aiRoundsBefore, Int aiCapacityBefore)
; And this one when the player asks for another mode and no "when" holds:
;   RegisterForExternalEvent("MWB_WeaponModeUnavailable", "OnUnavailable")
;   Function OnUnavailable(Weapon akWeapon, String asMode)
; asFrom, asTo and asMode (the mode the weapon stays in) are the names in the .json.

; Lowers the weapon in the player's hands (the game's own lowered pose, the one
; the weapon takes when not in use), or raises it back when it is already
; lowered. Only from the hip idle, first person, with a gun drawn; firing,
; aiming, reloading or sprinting raise it as usual.
Bool Function ToggleLowerWeapon() global native

; Moves rounds from what the player carries into the magazine of the gun in the
; player's hands, even past its capacity. Never makes ammo: with nothing left to
; carry over, it does nothing.
Function LoadRounds(int aiRounds) global native

; The magazine of the gun in the player's hands, with this many rounds: never
; more than the player carries, and it may go past its capacity.
Function SetLoadedRounds(int aiRounds) global native

; Fork and legacy bindings
Bool Function SwitchFireMode() global native
Bool Function SwitchMuzzleOMod() global native
Bool Function SwitchSightOMod() global native
Bool Function SwitchAmmunitionOMod() global native
Bool Function SwitchUnderbarrelOMod() global native
Bool Function SwitchOModGroup(String keyID) global native
Function NotifyWeaponGraph(string asEvent) global native
