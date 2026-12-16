# Greenfield Architecture

## 1. System boundary

The Android device is the control surface and durable local workspace. Hosted inference performs model computation. GitHub remains the remote source-control system. These are separate trust domains.

```text
Native Android UI (C++17 renderer)
        |
Application services / typed commands
        |-----------------------|
        |                       |
LLM Provider Adapter      GitHub Adapter
        |                       |
OpenRouter API             GitHub REST API
        |                       |
Model response             Branches / files / commits
        |                       |
Proposal validator         Approval-gated write executor
        |                       |
Founder diff review  <-----+----+
        |
Evidence Archive / local persistence
```

## 2. Core modules

- **UI and navigation:** native, custom-rendered interface; accessible touch targets; responsive layout.
- **Conversation service:** message history, cancellation, bounded context assembly, response streaming where supported.
- **Provider interface:** provider-neutral request/response contract. Initial adapter: OpenRouter chat-completions-compatible endpoint. Model IDs and free availability are configuration, not hard-coded assumptions.
- **Credential vault:** Android Keystore-backed encryption for provider and GitHub credentials. Never store credentials in source, assets, logs, backups, prompts, or evidence records.
- **Repository service:** repository selection, branch metadata, bounded directory listing, text-file reads, file-size and path validation.
- **Proposal service:** model output is an untrusted proposal. Validate paths, operations, size, and allowed file types before review.
- **Diff review:** show exact before/after changes, target repository, branch, base commit, and operation summary.
- **Write executor:** only runs after a distinct Founder approval. Create/use a non-default working branch, verify base SHA, write sequentially, then read back and record returned commit/blob SHAs.
- **Evidence ledger:** record intent, selected repository/branch, base SHA, proposed paths, approval event, result, commit SHA, verification result, and failure. Never record secrets.
- **Continuity:** local durable state, export/restore, and explicit provenance labels: Founder-provided, verified, unknown.

## 3. Authority and safety invariants

1. A model response is never proof that a change exists or that a test passed.
2. Model output cannot approve itself or invoke the write executor directly.
3. GitHub tokens are never sent to the model provider.
4. The model receives only the selected files and bounded context needed for the current task.
5. Default-branch writes, merges, PR approvals, releases, workflow changes, and destructive operations are disabled in the initial implementation.
6. Every write proposal is bound to a reviewed diff and a specific base commit SHA.
7. If the branch head changes after review, reject the write and require a refreshed proposal.
8. If a provider is unavailable or its free tier is exhausted, local workspace and evidence functions remain usable.
9. Every state claim carries provenance: Founder-provided, verified by artifact, or unknown.

## 4. Initial provider

OpenRouter is the first hosted inference adapter because it exposes an OpenAI-compatible API and can route to models marked free when available. The app must not assume a particular free model will remain available. The provider adapter must surface the actual returned model identifier, usage metadata when supplied, rate-limit failures, and provider errors.

## 5. Storage and network

- No model weights on device.
- Keep conversation history bounded and allow user deletion/export.
- Enforce request and response size limits.
- Use HTTPS only; reject unexpected redirects for credential-bearing requests.
- Redact likely secrets before context leaves the device.
- Network operations run off the UI thread and support timeout/cancellation.
- Never silently retry a write after an ambiguous network failure; inspect remote state first.

## 6. Build direction

Preserve the previously selected C++17 custom-rendered Android application with the existing Android Java bridge where required for platform APIs. Keep provider and GitHub transport behind narrow interfaces so transport implementation can evolve without rewriting the UI or institutional core.