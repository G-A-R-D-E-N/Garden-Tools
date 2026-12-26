import type { AssetHostObjects } from './assetHostObjects';
import type { PluginHostObjects } from './pluginHostObjects';

declare global {
  interface Window {
    chrome?: {
      webview?: {
        hostObjects?: PluginHostObjects & AssetHostObjects;
        addEventListener(type: string, listener: (event: MessageEvent) => void): void;
        removeEventListener(type: string, listener: (event: MessageEvent) => void): void;
      };
    };
  }
}

export {};
