# Daytona standalone PCVR automation (2026-12-04)

A = existing Ferrari external, :00/:30; B = independent Daytona PCVR, :15/:45 KST. The scheduler expands the existing single browser to two tabs, keeps GUI by default, and uses the existing login volume. No new container, no legacy Model2 C, no legacy DXVK/other development.

The dedicated GitHub SSOT is thp32tt/Model2VR-tools@daytona-pcvr, queue docs/automation/DAYTONA_PCVR_AUTODEV_QUEUE.json. Queue enable and scope must match. Set optional DAYTONA_PROJECT_URL to a real separate ChatGPT project home; if unset, the previously configured MODEL2_PROJECT_URL home only is used, with a fresh conversation. No fallback to OutRun; invalid/absent home blocks B only. Existing Model2 C history is not resumed.

Each B batch targets 20 minutes of actual development, bounded serial follow-ups (up to 3, 5-minute minimum gap, new stable reply, no busy/rate-limit override). A keeps its current policy. B rotates an idle chat after 60 minutes; an active reply is not interrupted. Static CI is not real headset/wheel validation. No guarantee of model execution duration. DAYTONA_AUTODEV_ENABLED=false disables the lane and restores base single slot.

Portainer: rebuild/redeploy the existing VR stack from the same branch and compose path; retain GUI and persistent volume. Inspect the separate Daytona status at /status and two tabs via noVNC. If project URL missing, set it and redeploy. No ROMs or proprietary APK code are distributed.
