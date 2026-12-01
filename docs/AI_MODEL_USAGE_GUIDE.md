# AIモデルの選び方（利用回数の目安）

この表は、モデル選択時の参考情報です。回数は固定の保証値ではなく、入力メールの長さ、回答の長さ、推論量、各サービスの利用制限・プランによって変動します。利用前に各サービスの最新の公式制限を確認してください。

## モデル別の目安

| 順位 | API | モデル | 1日の目安 | 向いている使い方 |
|---:|---|---|---:|---|
| 1 | Cloudflare Workers AI | `@cf/google/gemma-4-26b-a4b-it` | 約250回 ※ | メイン。要約・翻訳・長いメール |
| 2 | Groq | `openai/gpt-oss-120b` | 約70〜100回 | 相談・重要な返信案。応答速度重視 |
| 3 | Groq | `openai/gpt-oss-20b` | 約70〜100回 | 120bが上限に達した場合の予備。軽い処理 |
| 4 | Cloudflare Workers AI | `@cf/openai/gpt-oss-120b` | 約85回 ※ | Groqの120bの代替。長めのメール |
| 5 | Cloudflare Workers AI | `@cf/openai/gpt-oss-20b` | 約170回 ※ | 簡単な処理の予備 |
| 6 | Groq | `qwen/qwen3.8-27b` | 約70〜100回 | 画像対応機能の検証用（プレビュー版） |

## 回数の前提

- Groq：1回あたり入力・出力を合わせて約2,000〜3,000トークンとした概算です。
- Cloudflare Workers AI：入力2,000トークン・出力800トークンとした概算です。
- ※CloudflareのFree枠は1日10,000 Neuronsをモデル間で共有する前提です。表の回数は、そのモデルだけを使用した場合の概算であり、複数モデルを使う場合は合算できません。
- Groqはモデルごとに利用上限が異なります。TPM（Tokens Per Minute）の上限もあるため、長いメールでは1日の回数に達していなくても要求サイズ超過になる場合があります。
- Groqの回数はモデル・アカウント・プラン・日次制限の変更により異なります。表の約70〜100回は目安であり、保証値ではありません。

## 順位・品質について

順位は、提示された利用量の目安、性能、用途との相性をもとにした参考順位です。日本語の文章品質を同一条件で比較した評価ではありません。実際の業務メールでCloudflare GemmaとGroq GPT-OSS 120Bを試し、要約の正確さ、返信案の自然さ、相談内容への適合性を確認して選択してください。

## 公式情報

- [Groq Supported Models](https://console.groq.com/docs/models)
- [Groq Rate Limits](https://console.groq.com/docs/rate-limits)
- [Cloudflare Workers AI Models](https://developers.cloudflare.com/workers-ai/models/)
- [Cloudflare Workers AI Pricing](https://developers.cloudflare.com/workers-ai/platform/pricing/)
