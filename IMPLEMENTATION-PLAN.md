# Greenfield Implementation Plan

## Stage 0 — Foundation and reproducibility
- Establish isolated greenfield source root and build entry point.
- Document toolchain, minimum Android version, permissions, package identity, and reproducible build steps.
- Add CI that compiles native code, runs host tests, and produces a debug APK.
- Record build artifacts and checksums.

**Exit evidence:** CI run URL, passing test output, APK artifact, SHA-256, and install/launch test on the target phone.

## Stage 1 — Native shell and persistence
- Launchable native Android shell with NGL visual language.
- Founder workspace navigation and local durable records.
- Evidence Archive with provenance labels.
- Export/restore and storage diagnostics.
- No network dependency for core local functions.

## Stage 2 — Hosted LLM conversation
- Provider-neutral interface and OpenRouter adapter.
- Secure API-key entry and encrypted storage using Android Keystore.
- Model discovery/selection and actual model identifier display.
- Chat request/response, bounded history, timeouts, cancellation, error states.
- No secrets in logs or repository.
- Free-tier limits and availability shown as provider-controlled, not guaranteed.

**Exit evidence:** redacted request/response test, device test using user's own key, credential-at-rest review, and provider error/rate-limit tests.

## Stage 3 — GitHub repository reading
- Secure repository connection, scoped credential instructions, repository picker.
- Branch listing, bounded directory listing, text-file reads.
- File-size/path checks and secret filtering.
- Selected file context can be attached to a conversation with a visible manifest.

**Exit evidence:** live read from an authorized test repository, response metadata, and device test.

## Stage 4 — Proposed changes and approval-gated writes
- LLM may return structured file-change proposals only.
- Validate schema, allowed paths, file types, and maximum sizes.
- Show complete diff and target branch/base SHA.
- Require a separate explicit approval for each write batch.
- Write only to a non-default branch.
- Check branch head/base SHA immediately before write.
- Read back changed files and record commit SHA/blob SHA.
- Reject stale proposals and ambiguous write outcomes.

**Exit evidence:** test branch commit, exact diff, returned commit SHA, read-back match, and evidence ledger entry. No merge.

## Stage 5 — Multi-model and external integrations
- Add other compatible providers only after the first adapter is stable.
- Allow future self-hosted/OpenAI-compatible endpoints without changing the conversation or proposal contract.
- Add agent roles as explicit workflows with bounded permissions; no autonomous authority expansion.

## Immediate implementation order

1. Audit and isolate the existing Android/native build dependencies needed for a clean build.
2. Create a minimal greenfield native shell that compiles independently.
3. Add host tests and CI before adding network features.
4. Add the OpenRouter adapter and secure credential flow.
5. Add GitHub read, then proposal review, then branch-only writes.

## Non-goals for the first usable build

- Local model downloads or on-device inference.
- Autonomous agents with unrestricted repository access.
- Auto-merge, default-branch writes, workflow edits, release publishing.
- Full repository cloning or bulk context upload.
- Paid hosting or paid API dependency.