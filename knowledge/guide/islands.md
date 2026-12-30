---
type: Guide
title: Read the island map
description: Find a project, interpret activity indicators and advance its companion.
tags: [islands, activity, navigation, companion]
generated: { by: "process:codex", at: "2026-12-28T21:27:56Z" }
sources:
  - { id: window, resource: "repo:src/window/navigation.cpp" }
  - { id: hud, resource: "repo:src/window/hud.cpp" }
  - { id: settings, resource: "repo:src/island_settings.cpp" }
  - { id: visibility, resource: "repo:src/island_visibility.hpp" }
  - { id: night, resource: "repo:src/night_islands.cpp" }
  - { id: scene, resource: "repo:src/world_scene.cpp" }
  - { id: cast, resource: "repo:src/characters.cpp" }
  - { id: pet, resource: "repo:src/pets/companion.hpp" }
  - { id: rewards, resource: "repo:src/pets/companion.cpp" }
  - { id: behavior, resource: "repo:src/pets/pet_behavior.cpp" }
  - { id: progress, resource: "repo:src/pets/companion_hud.hpp" }
  - { id: motion, resource: "repo:src/plot_motion.cpp" }
  - { id: preferences, resource: "repo:src/island_preferences.hpp" }
  - { id: collection, resource: "repo:src/pets/pet_collection.cpp" }
  - { id: growth, resource: "repo:src/pets/pet_growth.hpp" }
  - { id: effects, resource: "repo:src/pets/pet_flourish.hpp" }
  - { id: variants, resource: "repo:src/pets/pet_variants.hpp" }
  - { id: badges, resource: "repo:src/pets/pet_badges.hpp" }
---

# Read the island map

Each island represents a project folder. Open the project selector at the top left or press **Tab** on the map. Select a project to focus it. Drag to pan, use the wheel or **+** and **−** to zoom, and press **Home** to fit all visible islands around the active controls. Use **Esc** to go back.[^window]

If a new folder has no hook activity yet, use **Characters → Add project**. The map excludes the home directory, filesystem roots and recognized generated Codex workspaces. A Git project under a generated workspace can still appear. [Project discovery](../architecture/relay.md) explains why two linked worktrees can have separate islands.[^scene]

If several folders have the same name, match their short numeric tags across the map, project picker, Settings, roster and chat. For example, `#1234 web` and `#5678 web` represent different folders. Hiding a folder keeps the other tags consistent. These labels omit parent paths. Project trust dialogs still show the exact folder, so review them before recording.[^scene][^settings]

## Choose which projects appear

Close chat and the roster. Open the gear beside the island style or choose **Projects → Settings**. Before screen sharing, check the map, roster and any open conversation for private details.

- **Solo** keeps only the selected island visible across restarts. A green gear marks this mode. If the project is unavailable, the map stays empty. **Exit solo → Leave solo** restores the previous visibility choices.
- **Hide** removes a project from the map, picker, placed roster and team status. After stopping screen sharing, choose **Hidden → Reveal names → Show** to restore it. Closing settings covers the names again.[^settings]

Windows sharing the same state check for visibility changes. A stale window cannot overwrite a newer Solo selection. If another window would reveal additional projects, the map stays covered here. After checking what changed, choose **Settings → Review change → Apply** in this window.[^settings][^visibility]

Unplaced characters remain available for placement. Hiding an island leaves its agents running, its hook activity visible to terminal consumers and its [saved data](../architecture/storage.md) intact. Shared chat text and filenames can still mention hidden projects.[^visibility]

## Hide idle characters

The default delay is **five minutes**. An idle character leaves the map, party bar and project’s visible agent list when the timer expires. Its island and companion stay in place. Characters return when they start work. Queued characters, leads waiting for teammates and other active characters stay visible on projects you can see.[^visibility][^scene]

1. Open **Gear → Idle 5 min**. The button shows your current setting. It also works in Solo.
2. Select **Immediately**, **1 min**, **5 min**, **15 min**, **30 min** or **Always show**. The choice applies to all visible islands, including sessions observed through hooks. It takes effect immediately and survives restarts.
3. For one placed character, open **[Characters](./characters.md)** and choose **Hide** or **Show** beside **Clone**. This overrides the timer until activity resumes, the character moves, you change the global delay or this window closes. Click the character’s name to read its chat or send work while it is hidden.[^window][^settings]

The delay counts from placement or the most recent known activity. A character that was idle while the app was closed can already be hidden when you reopen it. **Always show** restores idle portraits, subject to project visibility and the [hook session lifecycle](../architecture/relay.md). Use project **Hide** or **Solo** to control which projects appear during screen sharing. Hiding idle characters leaves saved chats accessible.[^cast][^visibility]

## Adult mode

**Adult mode starts off.** Open **Gear → Adult mode → On** to allow an occasional smoke break on any island. It works in Solo too. A visible idle character takes the break only on a quiet island. Hover over the character to see **Smoke break**. Switching to **Off** or starting work interrupts it immediately. The setting survives a restart. The workshop chimney can still puff while agents work.[^settings][^visibility][^motion][^scene]

If you chose **Immediately** for idle hiding, use **Show** on an idle character or select a longer delay to see idle animations.[^window]

## Interpret a portrait

| What you see | What you can infer |
| --- | --- |
| Three pulsing bars | The viewer considers the agent working. Hover for the current activity. |
| Gold pennant | The character is an assigned lead or the viewer sees active native children for this session. |
| A short session or subagent identifier | This is observed activity. Select the portrait for details. Open a [created character](./characters.md) to read its conversation. |
| A returning letter or data packet | A report or child stop triggered a handoff. Check the lead’s reply for errors and incomplete work. |
| A character no longer on the map | Check **Characters → Show** and the idle delay. The viewer also hides ended and stale hook sessions. Check [diagnostics](../operations/diagnostics.md) if a long job disappears. |

The party bar favors agents with active native children, then working agents, then recent activity. Matching uses the provider and session ID. A child with a short lifetime can start and end between updates.[^cast][^hud]

## Change the scene or hatch a companion

Select an island, close chat and the roster, then use **T** or the planet button to cycle through Meadow, Neon 2099, Cozy Cafe and Tokyo Nights. The selected island sets the sky. Each island retains its own style and companion stage across restarts.[^preferences]

Free teammates can share a cookie at Cozy Cafe or an umbrella in Tokyo. A rare high-five lands on the first try 95% of the time. Otherwise they glance at each other and try again. Work interrupts a social break. These scenes never create a task, a reply or pet XP.[^night][^motion]

Place a character to get an egg. Every nonempty reply saved for a character on this island contributes one light. At **3** replies click the egg or companion button to hatch a fox in Meadow and Cozy Cafe or a robot in Neon 2099 and Tokyo Nights. At **6** and **9**, click again to give it wings and a crown. After that, choose **Play**. Prompts, errors and hook events alone earn no lights.[^pet]

## Level up your companion

One nonempty saved character reply earns **1 XP** for the character’s island, including replies already counted before this update. Hidden idle characters still contribute. The counter survives transcript trimming. Playing, changing the island style and claiming upgrades never spend or earn XP.[^cast][^scene][^preferences]

Look below the project name for the level, title and progress bar. Hover over the pet or its button for current run XP, the cost of the next level and the next reward. Open **Projects** to compare levels and prestige ranks across visible islands.[^hud][^progress]

Every level through 25 changes your pet, its movement or its perch. Click **Hatch**, **Wings** and **Crown** as the three lights fill. If your island already has enough XP, you can claim all three upgrades in sequence. Later changes appear automatically after the crown.[^pet][^rewards][^growth]

| Levels | Changes in order |
| --- | --- |
| 1–5 | Egg, hatch, wings, crown, bright eyes |
| 6–10 | Ear tufts, star perch, pinions, ruby crown, scarf |
| 11–15 | Moon boots, racing stripe, painted wings, tail boost, heart charm |
| 16–20 | Royal perch, long scarf, gold tips, fireflies, levitation |
| 21–25 | Twin tails, lucky bell, royal crest, wing fan, heart flight |

From **30 through 9,995** a new Play effect unlocks every five levels. Major title changes also bring new features at these XP totals.[^effects][^pet]

| Level | Total XP | Title | Appearance |
| ---: | ---: | --- | --- |
| 1 | 0 | Rookie | Egg, then the three original upgrades |
| 10 | 27 | Trailblazer | Scarf |
| 50 | 147 | Dusk | New coat or shell colors |
| 100 | 297 | Skybound | A four-legged fox or a jet-powered glider |
| 500 | 1,617 | Twin Stars | Two floating stars |
| 1,000 | 3,964 | Celestial | Three tails or fins and a rotating halo |
| 5,000 | 136,247 | Aurora | Five tails or fins and crystal wings |
| 8,000 | 520,751 | Guardian | Seven tails or fins |
| 9,999 | 999,999 | Ascendant | Nine tails or fins with a star at each tip |

The early levels take three replies each. The last step alone takes 295 replies. At **9,999** the badge turns gold and reads **MAX**. With Ascendant equipped, click **Play** to send out the stars.[^pet][^progress][^rewards][^behavior]

## Open the pet collection

Select the island, close the roster or chat and click the chest beside the pet button. It reads **Pets** before the first prestige and shows **P1**, **P2** and so on afterward. The footer shows lifetime XP for this island. Use **Close**, **Esc** or click outside to return to the map.[^window][^collection]

### Variants

Click a look after hatching to equip it. The same choice applies to both companion types. Each unlock is guaranteed when the island reaches its target.[^variants][^preferences]

| Variant | Rarity | Requirement |
| --- | --- | --- |
| Classic | Base | Available from the start |
| Clover | Rare | 100 lifetime XP |
| Sakura | Epic | 1,000 lifetime XP |
| Frostbite | Epic | 10,000 lifetime XP |
| Magma | Legendary | 100,000 lifetime XP |
| Eclipse | Prestige | First confirmed prestige |

### Growth

Use the arrows or wheel to step between milestones. Drag the slider to skip ahead. You can preview locked rewards and see how much XP remains. Previews leave your equipped cosmetics untouched.[^collection]

After earning the crown, choose how **Play** looks. **Auto** follows the latest unlocked effect. **Use effect** pins the one you are previewing, and **Original** restores the original trick. The 1,994 effects combine a color palette, shape and motion. The first three are Dawn Star Burst, Coral Bolt Rain and Mint Paw Tide. The perch lights and fireflies pick up the equipped effect’s color.[^effects][^rewards][^collection]

### Evolution

Use **Pets → Evolution** to explore 23 milestones. Each marker represents one unlock. Drag across the strip or use the arrows or wheel to move one step at a time. A locked preview shows the remaining XP. You can inspect each style by closing the collection, changing the island with **T** and reopening it.[^window][^collection]

After earning a crown, choose **Equip form** to keep a favorite body, home and set of habits. Choose **Auto** to follow the highest evolution you have ever earned. The variant and the Play effect have their own controls. Changing a form costs no XP and keeps all three choices available across restarts and prestige.[^collection][^preferences]

The following behaviors happen on the map during normal work. Desk visits use visible characters. Handoff and return animations follow team activity. Your companion never sends a prompt, assigns work or earns XP by flying.[^behavior][^motion][^scene]

| Level | Run XP | Milestone | What to watch for in Meadow and Neon 2099 |
| ---: | ---: | --- | --- |
| 25 | 72 | Heart flight | A heart floats beside the perch. The fox has two tails and the robot has two fins. |
| 30 | 87 | Favorite spot | The pet waits near a favorite workstation between trips. |
| 35 | 102 | First find | After a reply the pet carries a seed or power cell home. |
| 40 | 117 | Taking care | The pet waters the sprout or recharges the cell. |
| 45 | 132 | A place of its own | A leafy nest or charging dock surrounds the perch. |
| 50 | 147 | Dusk | During quiet periods the pet settles in to sleep or recharge. |
| 75 | 222 | First jumps | Two short hops take the pet toward a nearby desk. |
| 100 | 297 | Skybound | The fox stretches out on four paws and the robot opens its jets. Both glide between desks. |
| 250 | 761 | Homeward | The pet circles back on its return trip. |
| 500 | 1,617 | Twin Stars | The pet accompanies a letter or data packet during a handoff. |
| 1,000 | 3,964 | Celestial | Three tails or fins steer the pet onto a narrow perch. Flight lessons begin. |
| 2,000 | 13,750 | Rooftop roost | A raised lookout gives the pet a view over the team. |
| 3,500 | 52,075 | Diving practice | The pet folds its limbs, drops from the lookout and brakes for landing. |
| 5,000 | 136,247 | Aurora | Five tails or fins fan out after a dive below the island. |
| 6,500 | 285,921 | Hidden garden | Look below the front edge for a hanging garden or a strip of lights. |
| 7,500 | 431,799 | Updraft | The pet spirals from the lower garden or lights back to the lookout. |
| 8,000 | 520,751 | Guardian | Seven tails or fins support steeper turns above desks. The pet lands near a reporting worker. |
| 8,500 | 621,348 | Formation flight | The pet flies between two reports that return to a lead together. |
| 9,000 | 734,319 | First star | A single guide star leaves the pet to visit the crew. |
| 9,500 | 860,391 | Star paths | Three stars follow separate paths home. |
| 9,900 | 971,171 | Rehearsal | Seven stars practice a formation above the original perch. |
| 9,995 | 998,823 | Final approach | Two extra lights appear at the nest or dock. |
| 9,999 | 999,999 | Ascendant | Nine stars leave the moving tips, fan out among the crew and reunite with the pet. |

**Flight lessons** follow current-run XP from level 1,000 onward. Hover over your pet or check the Evolution footer for progress. Each lesson takes 100–250 saved replies and changes a turn, climb or bank during a practice flight. Lessons finish exactly at major unlocks. If you pinned an early form, switch back to Auto to see the later maneuvers. The counter starts over with the next run.[^pet][^behavior][^progress][^collection]

### Badges

Hover over a locked badge for progress. Lifetime achievements stay earned through theme switches and prestige.[^badges][^preferences]

| Badge | Unlock |
| --- | --- |
| Hello World | First saved reply |
| Royalty | Claim the crown |
| Hidden Gem | 100 lifetime XP |
| High Flyer | Reach level 100 |
| Star Chaser | Reach level 1,000 |
| Treasure | 100,000 lifetime XP |
| Summit | Reach level 9,999 |
| Encore | Prestige once |

### Prestige

With a crown and **999,999 XP** in the current run, select **Prestige**. Check the next rank and starting level, then choose **Confirm prestige** or **Cancel**. **Esc** cancels a pending confirmation. Prestige is optional and permanent.[^collection]

Each confirmed rank uses exactly 999,999 XP. With 1,000,007 lifetime XP, for example, the first prestige starts the next run at level 3 with 8 XP. You keep your crown, all unlocked forms, equipped choices, variants, effects, badges and lifetime total. You can leave the pet at **MAX** for as long as you like. Extra saved replies still count.[^pet][^preferences]

[^collection]: Collection previews, controls and confirmation in `src/pets/pet_collection.cpp`.
[^growth]: Per-level reward names in `src/pets/pet_growth.hpp`.
[^effects]: Play palettes, shapes and movements in `src/pets/pet_flourish.hpp`.
[^variants]: Variant unlock conditions in `src/pets/pet_variants.hpp`.
[^badges]: Permanent badge conditions in `src/pets/pet_badges.hpp`.
[^window]: Map controls, idle visibility overrides and companion actions in `src/window/navigation.cpp`.
[^hud]: Party portraits, project list and pet controls in `src/window/hud.cpp`.
[^settings]: Settings actions and confirmation steps in `src/island_settings.cpp`.
[^visibility]: Saved visibility and filtered roster in `src/island_visibility.hpp`.
[^scene]: Project filtering, ordering and aggregation in `src/world_scene.cpp`.
[^cast]: Session matching and saved reply counts in `src/characters.cpp`.
[^preferences]: Per-project persistence in `src/island_preferences.hpp`.
[^pet]: Upgrade requirements, level thresholds and titles in `src/pets/companion.hpp`.
[^rewards]: Fox and robot models, wings, tails and fins in `src/pets/companion.cpp`.
[^behavior]: Flight paths, habitats, reply visits and guide stars in `src/pets/pet_behavior.cpp`.
[^progress]: Progress bar and hover details in `src/pets/companion_hud.hpp`.
[^night]: Cozy Cafe and Tokyo scenery, props and gestures in `src/night_islands.cpp`.
[^motion]: Idle break scheduling and interruption in `src/plot_motion.cpp`.
