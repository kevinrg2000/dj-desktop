# Equipo multiagente — Codex local

Objetivo: trabajar desde un único proyecto local de Codex en ChatGPT escritorio/CLI; el chat principal orquesta agentes configurados en .codex/agents/. No usar Dot para el desarrollo. No requiere construir otro orquestador ni contratar API para comenzar: usa la suscripción y límites de Codex existentes. Modelos disponibles dependen del cliente y plan; si un perfil no está disponible, detenerse e informar, no sustituir silenciosamente.

| Rol | Modelo inicial | Resultado |
|---|---|---|
| Orchestrator (chat principal) | GPT-6.3 Astra / high | Descompone, coordina contratos, verifica gates, informa a Kevin |
| planner | GPT-6.3 Astra / xhigh | Especificación y aceptación, riesgos, ADR y plan |
| designer | GPT-6.3 Astra / high + Impeccable | Diseño original, mockup/estados/tokens, aprobación visual |
| developer | GPT-6.2 Sol / medium | Implementación normal con tests |
| routine_developer | GPT-6 Luna / high | Cambios simples y repetitivos; no DSP ni concurrencia |
| feature_benchmark | GPT-6.3 Astra / high | Comparación de funciones, evidencia, diferencias y pruebas de aceptación |
| audio_auditor | GPT-6.3 Astra / high | Auditoría independiente de sonido por función y transición |
| qa | GPT-6.3 Astra / high | Review y resultados independientes con pruebas |

No lanzar todos para cada tarea. Costo/tiempo se controla por riesgo: 1 agente para tareas triviales; planner + developer + QA en una historia; diseño en paralelo con planificación cuando no dependa del contrato; Astra para problemas DSP/concurrencia críticos. La calidad no proviene de contar agentes, sino de evidencia, separación, especificaciones y gates. No ejecutar múltiples escritores en los mismos archivos. Solo usar worktrees separados si hay cambios realmente independientes; cada agente reporta SHA/rama y lista de ownership.

## Workflow
1. Orchestrator selecciona una vertical y revisa AGENTS.md. Si Kevin solicita una comparación, encarga a `feature_benchmark` el flujo y el producto de referencia según [Benchmark](BENCHMARK.md). El planificador utiliza la evidencia publicada y declara los límites. Si Codex no reconoce el perfil, registrar el bloqueo y la autoría real de la investigación.
2. Planner produce alcance, criterios y test plan; Designer trabaja en paralelo donde sea seguro, prepara propuesta visual, sin tocar motor. Si Impeccable no está disponible, reportar y pedir instalación/activación; no afirmar auditoría. El prototipo web es solo diseño, UI real JUCE.
3. Orchestrator valida el plan, espera aprobación de Kevin para UX y decisiones que cambien arquitectura/licencias/alcance.
4. Developer implementa la especificación y tests. Routine developer únicamente si tarea de bajo riesgo. Para cambios DSP críticos el orquestador usa un agente de alta capacidad, no delega a Luna.
5. El orquestador solicita a `audio_auditor` la [auditoría de sonido por función](AUDITORIA_AUDIO.md) de cada corte sobre la misma revisión. Si el perfil no se carga, registrar el bloqueo sin atribuirle otras pruebas. QA recibe especificación y el diff exacto, revisa y prueba por separado; ningún merge por autovalidación del autor. Defectos vuelven a Developer.
6. Orchestrator revisa evidencia, resuelve bloqueos, repite QA y presenta PASS/FAIL/BLOCKED, archivos, pruebas por SO, SHA, cobertura y riesgos. Gate de GitHub CI; Kevin decide merge/release. No hacer falso PASS.

## Prompt de arranque (pegar en chat local de Codex)
```
Actúa como orquestador de DJ Desktop. Lee AGENTS.md, docs/PRODUCT.md,
docs/ARCHITECTURE.md, docs/ROADMAP.md y docs/AGENT_WORKFLOW.md.
Confirma que los agentes planner, designer, developer, routine_developer, feature_benchmark, audio_auditor y qa
se reconocen y sus modelos están disponibles. Usa subagentes personalizados
según el flujo. Primero invoca planner para diseñar Fase 0, y designer con
Impeccable para una propuesta separada de interfaz de dos decks. No implementes
antes de que el plan y la propuesta visual sean aprobados. Después asigna al
developer el slice mínimo, y QA independiente sobre su diff. No cambies
permisos, no compres nada, no publiques ni generes material musical.
Usa worktrees solo para cambios independientes. Reporta lo comprobado y bloqueado.
```

Para comenzar abre el repositorio local en Codex escritorio, elige el modelo orquestador y revisa que la configuración del proyecto sea de confianza. Si usas CLI, abre en la raíz y usa /subagents. Los agentes heredan sandbox y approvals, por lo que la separación de responsabilidades es instrucción y gates de revisión, no un aislamiento automático de permisos. Ver [subagents](https://learn.chatgpt.com/docs/agent-configuration/subagents) y [proyectos](https://learn.chatgpt.com/docs/projects).
