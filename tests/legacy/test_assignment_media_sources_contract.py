from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
ASSIGNMENT = ROOT / "Runtime/Engine/Asset/CIFAssetAssignment.js"


def test_assignment_ui_exposes_all_media_sources():
    source = ASSIGNMENT.read_text(encoding="utf-8")
    expected = {
        "openclipart": "Openclipart",
        "heroicons": "Heroicons",
        "lucide": "Lucide",
        "kenney": "Kenney SFX",
        "freesound": "Freesound",
        "incompetech": "Incompetech Music",
    }
    for provider, label in expected.items():
        assert f'data-assignment-source="{provider}"' in source
        assert label in source
        assert f"{provider}:{{provider:'{provider}'" in source


def test_assignment_media_uses_shared_media_preview_and_download_actions():
    source = ASSIGNMENT.read_text(encoding="utf-8")
    assert "const previewAction=mediaProvider?'media-preview'" in source
    assert 'data-media-provider=' in source
    assert 'data-media-id=' in source
    assert 'data-action="media-download"' in source
    assert "mediaProviderName==='freesound'?'':" in source
    assert 'data-media-inline-thumbnail' in source
    assert 'class=\"media-audio-play\"' in source
    assert 'HydrateAssignmentMediaThumbnails' in source
