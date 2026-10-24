// One place for the brand (trademark check pending) and the single call to action.
export const NAME = 'LIGHTKEEP';
export const NOTIFY_EMAIL = 'facundoarenas29@gmail.com';
export const NOTIFY_SUBJECT = `${NAME}: notify me when it's ready`;
export const mailto = (from?: string) =>
  `mailto:${NOTIFY_EMAIL}?subject=${encodeURIComponent(NOTIFY_SUBJECT)}&body=${encodeURIComponent(
    `Please tell me when ${NAME} is ready.` + (from ? `\n\nMy address: ${from}` : ''),
  )}`;

// Facts (from the project's DESIGN.md and PICO.md). Nothing else is stated as fact on the page.
export const FACTS = {
  screen: [320, 240] as const,
  ramBudget: 409_600,
  frameMs: 33.3,
  nearBlocks: 20,
  farBlocks: 56,
  farGrid: 28,
  farCellBlocks: 4,
  farGridBytes: 784,
  torchBlocks: 13,
  shadowKeep: [150, 256] as const,
  sunMarks: [0.8, 1.6, 2.4, 3.2, 4.0, 9.5, 23] as const,
  rayGrid: [160, 120] as const,
  worldWindow: 48,
  saveSector: 3840,
  checkedFrames: 3000,
};

export const SCENES = ['meadow_day', 'forest_dusk', 'cave_torch', 'shore_night', 'vista_far'] as const;
export const SCENE_LABEL: Record<string, string> = {
  meadow_day: 'Meadow, day', forest_dusk: 'Forest, dusk', cave_torch: 'Cave, torch', shore_night: 'Shore, night', vista_far: 'Far vista',
};
