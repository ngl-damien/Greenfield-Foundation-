# No_Gas_Labs™ — Greenfield Foundation

A clean foundation for a native Android institution with hosted AI and Founder-controlled GitHub integration.

## Current status

This repository has been created as a separate greenfield project. The current contents establish the architecture and implementation boundaries; they are not a completed Android application or APK.

## Product target

A phone-first native Android application providing:
- a persistent Founder workspace and evidence archive;
- hosted LLM conversations, initially through OpenRouter-compatible inference;
- scoped GitHub repository browsing and file reading;
- AI-generated change proposals with exact diffs;
- explicit Founder approval before repository writes;
- durable operation evidence and continuity records.

## Non-negotiable constraints

- $0 operating-cost target; free inference tiers only where currently available. Free capacity is not guaranteed.
- No model weights or large model caches on the phone.
- Native C++17 custom-rendered Android direction. No WebView, PWA, or Kotlin/Compose without a new Founder decision.
- Provider credentials and GitHub credentials remain separate and protected.
- Model output is untrusted; it cannot approve or execute its own proposals.
- No automatic merge, PR approval, release, workflow edit, destructive action, or default-branch write.
- Evidence labels: Founder-provided, verified by artifact, unknown.

## Documents

- [Architecture](ARCHITECTURE.md)
- [Implementation plan](IMPLEMENTATION-PLAN.md)

## Verification standard

A model's assertion is never sufficient evidence that the state it describes is correct. Build, test, device, provider, and GitHub-write claims require artifacts such as CI output, test output, checksums, resolving URLs, returned commit SHAs, read-back results, or Founder confirmation.

## Native institutional world slice (proposed)

The native Android candidate now renders the C++ institutional catalog as the primary
screen: a 3-by-3 map of Guild Hall, Evidence Archive, Decision Chamber, RAE Workbench,
Research Observatory, TownSquare, Moonshot Field, Academy, and Armor Bearer Forge.
Tapping a location opens its institutional function, bound quest objectives, and
bounded NPC roles. The renderer links the same `world/` domain library used by the
host-side tests; it does not maintain a second copy of the catalog.

This first slice is deliberately read-only. Browsing does not create travel evidence,
complete objectives, award XP, mutate inventory, or grant authority. Native rendering
and Android compilation are proposed until exact-head CI passes; physical-device
installation, touch acceptance, persistence, offline recovery, multiplayer, and
Founder acceptance remain unverified.
