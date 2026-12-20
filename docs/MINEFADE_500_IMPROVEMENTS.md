# Minefade — Plan maestro de 500 mejoras

**Base:** Release 1.0.2, rama `release/1.0.2-hud-repair`. **Rama de trabajo:** `release/1.0.3-phase1`.

**Estado del renderizado:** MF-003 queda CORREGIDO en el registro por confirmación expresa del usuario. No se reabre sin una regresión nueva.

**Regla de entrega:** conservar `applicationId`, certificado, ABI, mundos y contenido existente. Cada APK candidata debe superar pruebas automatizadas, firma, instalación sobre la versión anterior, apertura/guardado/reapertura de mundos y comprobación de contenido. No se declara prueba física si no se ha realizado.

## Distribución de fases

| Fase | Mejoras | Enfoque |
|---|---:|---|
| 1 | 1–167 | Estabilidad de núcleo, renderer, chunks, guardados y Android |
| 2 | 168–334 | Terreno, biomas, entidades, inventario, mods y LAN |
| 3 | 335–500 | Interfaces, experiencia móvil, contenido, seguridad y releases |

Las 34 acciones de ingeniería siguientes se aplican a cada subsistema. El número de cada mejora es único; cuando una acción se repite en otro subsistema, la implementación y sus pruebas deben ser específicas de ese subsistema.

## Núcleo Rust y frontera FFI — Fase 1

1. Definir contrato de entradas, salidas y estados válidos — núcleo rust y frontera ffi. **[HECHO: contrato de FFI revisado]**
2. Documentar invariantes que nunca deben romperse — núcleo rust y frontera ffi.
3. Validar límites, tamaños y valores no finitos — núcleo rust y frontera ffi.
4. Rechazar identificadores y referencias desconocidas de forma segura — núcleo rust y frontera ffi.
5. Evitar mutaciones parciales cuando una operación falla — núcleo rust y frontera ffi.
6. Añadir pruebas unitarias de rutas correctas — núcleo rust y frontera ffi. **[HECHO: pruebas FFI añadidas en esta rama]**
7. Añadir pruebas de entradas vacías y límites extremos — núcleo rust y frontera ffi. **[HECHO: pruebas FFI añadidas en esta rama]**
8. Añadir pruebas de estados inválidos y datos corruptos — núcleo rust y frontera ffi. **[HECHO: pruebas FFI añadidas en esta rama]**
9. Añadir pruebas de regresión para fallos ya corregidos — núcleo rust y frontera ffi. **[HECHO: pruebas FFI añadidas en esta rama]**
10. Añadir pruebas de integración con el módulo consumidor — núcleo rust y frontera ffi.
11. Añadir pruebas deterministas con semillas y fixtures fijos — núcleo rust y frontera ffi.
12. Añadir pruebas basadas en propiedades para combinaciones aleatorias — núcleo rust y frontera ffi.
13. Añadir fuzzing de parsers y fronteras externas — núcleo rust y frontera ffi.
14. Comprobar overflow, underflow y conversiones de tipos — núcleo rust y frontera ffi.
15. Comprobar que la memoria reservada siempre se libera — núcleo rust y frontera ffi.
16. Comprobar que liberar recursos repetidamente es seguro — núcleo rust y frontera ffi.
17. Evitar copias temporales innecesarias en rutas calientes — núcleo rust y frontera ffi.
18. Establecer presupuestos máximos de memoria y trabajo — núcleo rust y frontera ffi.
19. Medir latencia media, p95 y p99 por operación — núcleo rust y frontera ffi.
20. Medir asignaciones, bytes procesados y picos de memoria — núcleo rust y frontera ffi.
21. Separar trabajo crítico de tareas diferibles — núcleo rust y frontera ffi.
22. Definir límites de cola y política de backpressure — núcleo rust y frontera ffi.
23. Cancelar tareas obsoletas al cambiar el estado de mundo — núcleo rust y frontera ffi.
24. Evitar condiciones de carrera entre productor y consumidor — núcleo rust y frontera ffi.
25. Definir propiedad única de los recursos y sus hilos — núcleo rust y frontera ffi.
26. Recuperar el estado anterior si falla la publicación de resultados — núcleo rust y frontera ffi.
27. Registrar errores con contexto suficiente para reproducirlos — núcleo rust y frontera ffi.
28. Separar errores recuperables de fallos fatales — núcleo rust y frontera ffi.
29. Añadir contadores de éxito, fallo, reintento y descarte — núcleo rust y frontera ffi.
30. Probar suspensión, reanudación y cierre ordenado — núcleo rust y frontera ffi.
31. Probar pérdida y recreación de recursos del sistema — núcleo rust y frontera ffi.
32. Comprobar compatibilidad entre versiones de datos — núcleo rust y frontera ffi.
33. Documentar límites conocidos y comportamiento de fallback — núcleo rust y frontera ffi.
34. Agregar el conjunto de pruebas a la puerta obligatoria de CI — núcleo rust y frontera ffi.

## Renderizado y recursos GLES — Fase 1

35. Definir contrato de entradas, salidas y estados válidos — renderizado y recursos gles.
36. Documentar invariantes que nunca deben romperse — renderizado y recursos gles.
37. Validar límites, tamaños y valores no finitos — renderizado y recursos gles.
38. Rechazar identificadores y referencias desconocidas de forma segura — renderizado y recursos gles.
39. Evitar mutaciones parciales cuando una operación falla — renderizado y recursos gles.
40. Añadir pruebas unitarias de rutas correctas — renderizado y recursos gles.
41. Añadir pruebas de entradas vacías y límites extremos — renderizado y recursos gles.
42. Añadir pruebas de estados inválidos y datos corruptos — renderizado y recursos gles.
43. Añadir pruebas de regresión para fallos ya corregidos — renderizado y recursos gles. **[HECHO: regresión MF-003 registrada como corregida por confirmación del usuario]**
44. Añadir pruebas de integración con el módulo consumidor — renderizado y recursos gles.
45. Añadir pruebas deterministas con semillas y fixtures fijos — renderizado y recursos gles.
46. Añadir pruebas basadas en propiedades para combinaciones aleatorias — renderizado y recursos gles.
47. Añadir fuzzing de parsers y fronteras externas — renderizado y recursos gles.
48. Comprobar overflow, underflow y conversiones de tipos — renderizado y recursos gles.
49. Comprobar que la memoria reservada siempre se libera — renderizado y recursos gles.
50. Comprobar que liberar recursos repetidamente es seguro — renderizado y recursos gles.
51. Evitar copias temporales innecesarias en rutas calientes — renderizado y recursos gles.
52. Establecer presupuestos máximos de memoria y trabajo — renderizado y recursos gles.
53. Medir latencia media, p95 y p99 por operación — renderizado y recursos gles.
54. Medir asignaciones, bytes procesados y picos de memoria — renderizado y recursos gles.
55. Separar trabajo crítico de tareas diferibles — renderizado y recursos gles.
56. Definir límites de cola y política de backpressure — renderizado y recursos gles.
57. Cancelar tareas obsoletas al cambiar el estado de mundo — renderizado y recursos gles.
58. Evitar condiciones de carrera entre productor y consumidor — renderizado y recursos gles.
59. Definir propiedad única de los recursos y sus hilos — renderizado y recursos gles.
60. Recuperar el estado anterior si falla la publicación de resultados — renderizado y recursos gles.
61. Registrar errores con contexto suficiente para reproducirlos — renderizado y recursos gles.
62. Separar errores recuperables de fallos fatales — renderizado y recursos gles.
63. Añadir contadores de éxito, fallo, reintento y descarte — renderizado y recursos gles.
64. Probar suspensión, reanudación y cierre ordenado — renderizado y recursos gles.
65. Probar pérdida y recreación de recursos del sistema — renderizado y recursos gles.
66. Comprobar compatibilidad entre versiones de datos — renderizado y recursos gles.
67. Documentar límites conocidos y comportamiento de fallback — renderizado y recursos gles.
68. Agregar el conjunto de pruebas a la puerta obligatoria de CI — renderizado y recursos gles.

## Streaming, chunks y colas de trabajo — Fase 1

69. Definir contrato de entradas, salidas y estados válidos — streaming, chunks y colas de trabajo.
70. Documentar invariantes que nunca deben romperse — streaming, chunks y colas de trabajo.
71. Validar límites, tamaños y valores no finitos — streaming, chunks y colas de trabajo.
72. Rechazar identificadores y referencias desconocidas de forma segura — streaming, chunks y colas de trabajo.
73. Evitar mutaciones parciales cuando una operación falla — streaming, chunks y colas de trabajo.
74. Añadir pruebas unitarias de rutas correctas — streaming, chunks y colas de trabajo.
75. Añadir pruebas de entradas vacías y límites extremos — streaming, chunks y colas de trabajo.
76. Añadir pruebas de estados inválidos y datos corruptos — streaming, chunks y colas de trabajo.
77. Añadir pruebas de regresión para fallos ya corregidos — streaming, chunks y colas de trabajo.
78. Añadir pruebas de integración con el módulo consumidor — streaming, chunks y colas de trabajo.
79. Añadir pruebas deterministas con semillas y fixtures fijos — streaming, chunks y colas de trabajo.
80. Añadir pruebas basadas en propiedades para combinaciones aleatorias — streaming, chunks y colas de trabajo.
81. Añadir fuzzing de parsers y fronteras externas — streaming, chunks y colas de trabajo.
82. Comprobar overflow, underflow y conversiones de tipos — streaming, chunks y colas de trabajo.
83. Comprobar que la memoria reservada siempre se libera — streaming, chunks y colas de trabajo.
84. Comprobar que liberar recursos repetidamente es seguro — streaming, chunks y colas de trabajo.
85. Evitar copias temporales innecesarias en rutas calientes — streaming, chunks y colas de trabajo.
86. Establecer presupuestos máximos de memoria y trabajo — streaming, chunks y colas de trabajo.
87. Medir latencia media, p95 y p99 por operación — streaming, chunks y colas de trabajo.
88. Medir asignaciones, bytes procesados y picos de memoria — streaming, chunks y colas de trabajo.
89. Separar trabajo crítico de tareas diferibles — streaming, chunks y colas de trabajo.
90. Definir límites de cola y política de backpressure — streaming, chunks y colas de trabajo.
91. Cancelar tareas obsoletas al cambiar el estado de mundo — streaming, chunks y colas de trabajo.
92. Evitar condiciones de carrera entre productor y consumidor — streaming, chunks y colas de trabajo.
93. Definir propiedad única de los recursos y sus hilos — streaming, chunks y colas de trabajo.
94. Recuperar el estado anterior si falla la publicación de resultados — streaming, chunks y colas de trabajo.
95. Registrar errores con contexto suficiente para reproducirlos — streaming, chunks y colas de trabajo.
96. Separar errores recuperables de fallos fatales — streaming, chunks y colas de trabajo.
97. Añadir contadores de éxito, fallo, reintento y descarte — streaming, chunks y colas de trabajo.
98. Probar suspensión, reanudación y cierre ordenado — streaming, chunks y colas de trabajo.
99. Probar pérdida y recreación de recursos del sistema — streaming, chunks y colas de trabajo.
100. Comprobar compatibilidad entre versiones de datos — streaming, chunks y colas de trabajo.
101. Documentar límites conocidos y comportamiento de fallback — streaming, chunks y colas de trabajo.

## Guardado, carga y migración de mundos — Fase 1

102. Definir contrato de entradas, salidas y estados válidos — guardado, carga y migración de mundos.
103. Documentar invariantes que nunca deben romperse — guardado, carga y migración de mundos.
104. Validar límites, tamaños y valores no finitos — guardado, carga y migración de mundos.
105. Rechazar identificadores y referencias desconocidas de forma segura — guardado, carga y migración de mundos.
106. Evitar mutaciones parciales cuando una operación falla — guardado, carga y migración de mundos.
107. Añadir pruebas unitarias de rutas correctas — guardado, carga y migración de mundos.
108. Añadir pruebas de entradas vacías y límites extremos — guardado, carga y migración de mundos.
109. Añadir pruebas de estados inválidos y datos corruptos — guardado, carga y migración de mundos.
110. Añadir pruebas de regresión para fallos ya corregidos — guardado, carga y migración de mundos.
111. Añadir pruebas de integración con el módulo consumidor — guardado, carga y migración de mundos.
112. Añadir pruebas deterministas con semillas y fixtures fijos — guardado, carga y migración de mundos.
113. Añadir pruebas basadas en propiedades para combinaciones aleatorias — guardado, carga y migración de mundos.
114. Añadir fuzzing de parsers y fronteras externas — guardado, carga y migración de mundos.
115. Comprobar overflow, underflow y conversiones de tipos — guardado, carga y migración de mundos.
116. Comprobar que la memoria reservada siempre se libera — guardado, carga y migración de mundos.
117. Comprobar que liberar recursos repetidamente es seguro — guardado, carga y migración de mundos.
118. Evitar copias temporales innecesarias en rutas calientes — guardado, carga y migración de mundos.
119. Establecer presupuestos máximos de memoria y trabajo — guardado, carga y migración de mundos.
120. Medir latencia media, p95 y p99 por operación — guardado, carga y migración de mundos.
121. Medir asignaciones, bytes procesados y picos de memoria — guardado, carga y migración de mundos.
122. Separar trabajo crítico de tareas diferibles — guardado, carga y migración de mundos.
123. Definir límites de cola y política de backpressure — guardado, carga y migración de mundos.
124. Cancelar tareas obsoletas al cambiar el estado de mundo — guardado, carga y migración de mundos.
125. Evitar condiciones de carrera entre productor y consumidor — guardado, carga y migración de mundos.
126. Definir propiedad única de los recursos y sus hilos — guardado, carga y migración de mundos.
127. Recuperar el estado anterior si falla la publicación de resultados — guardado, carga y migración de mundos.
128. Registrar errores con contexto suficiente para reproducirlos — guardado, carga y migración de mundos.
129. Separar errores recuperables de fallos fatales — guardado, carga y migración de mundos.
130. Añadir contadores de éxito, fallo, reintento y descarte — guardado, carga y migración de mundos.
131. Probar suspensión, reanudación y cierre ordenado — guardado, carga y migración de mundos.
132. Probar pérdida y recreación de recursos del sistema — guardado, carga y migración de mundos.
133. Comprobar compatibilidad entre versiones de datos — guardado, carga y migración de mundos.
134. Documentar límites conocidos y comportamiento de fallback — guardado, carga y migración de mundos.

## Ciclo de vida Android y JNI — Fase 1

135. Definir contrato de entradas, salidas y estados válidos — ciclo de vida android y jni.
136. Documentar invariantes que nunca deben romperse — ciclo de vida android y jni.
137. Validar límites, tamaños y valores no finitos — ciclo de vida android y jni.
138. Rechazar identificadores y referencias desconocidas de forma segura — ciclo de vida android y jni.
139. Evitar mutaciones parciales cuando una operación falla — ciclo de vida android y jni.
140. Añadir pruebas unitarias de rutas correctas — ciclo de vida android y jni.
141. Añadir pruebas de entradas vacías y límites extremos — ciclo de vida android y jni.
142. Añadir pruebas de estados inválidos y datos corruptos — ciclo de vida android y jni.
143. Añadir pruebas de regresión para fallos ya corregidos — ciclo de vida android y jni.
144. Añadir pruebas de integración con el módulo consumidor — ciclo de vida android y jni.
145. Añadir pruebas deterministas con semillas y fixtures fijos — ciclo de vida android y jni.
146. Añadir pruebas basadas en propiedades para combinaciones aleatorias — ciclo de vida android y jni.
147. Añadir fuzzing de parsers y fronteras externas — ciclo de vida android y jni.
148. Comprobar overflow, underflow y conversiones de tipos — ciclo de vida android y jni.
149. Comprobar que la memoria reservada siempre se libera — ciclo de vida android y jni.
150. Comprobar que liberar recursos repetidamente es seguro — ciclo de vida android y jni.
151. Evitar copias temporales innecesarias en rutas calientes — ciclo de vida android y jni.
152. Establecer presupuestos máximos de memoria y trabajo — ciclo de vida android y jni.
153. Medir latencia media, p95 y p99 por operación — ciclo de vida android y jni.
154. Medir asignaciones, bytes procesados y picos de memoria — ciclo de vida android y jni.
155. Separar trabajo crítico de tareas diferibles — ciclo de vida android y jni.
156. Definir límites de cola y política de backpressure — ciclo de vida android y jni.
157. Cancelar tareas obsoletas al cambiar el estado de mundo — ciclo de vida android y jni.
158. Evitar condiciones de carrera entre productor y consumidor — ciclo de vida android y jni.
159. Definir propiedad única de los recursos y sus hilos — ciclo de vida android y jni.
160. Recuperar el estado anterior si falla la publicación de resultados — ciclo de vida android y jni.
161. Registrar errores con contexto suficiente para reproducirlos — ciclo de vida android y jni.
162. Separar errores recuperables de fallos fatales — ciclo de vida android y jni.
163. Añadir contadores de éxito, fallo, reintento y descarte — ciclo de vida android y jni.
164. Probar suspensión, reanudación y cierre ordenado — ciclo de vida android y jni.
165. Probar pérdida y recreación de recursos del sistema — ciclo de vida android y jni.
166. Comprobar compatibilidad entre versiones de datos — ciclo de vida android y jni.
167. Documentar límites conocidos y comportamiento de fallback — ciclo de vida android y jni.

## Generación del terreno y estructuras — Fase 2

168. Definir contrato de entradas, salidas y estados válidos — generación del terreno y estructuras.
169. Documentar invariantes que nunca deben romperse — generación del terreno y estructuras.
170. Validar límites, tamaños y valores no finitos — generación del terreno y estructuras.
171. Rechazar identificadores y referencias desconocidas de forma segura — generación del terreno y estructuras.
172. Evitar mutaciones parciales cuando una operación falla — generación del terreno y estructuras.
173. Añadir pruebas unitarias de rutas correctas — generación del terreno y estructuras.
174. Añadir pruebas de entradas vacías y límites extremos — generación del terreno y estructuras.
175. Añadir pruebas de estados inválidos y datos corruptos — generación del terreno y estructuras.
176. Añadir pruebas de regresión para fallos ya corregidos — generación del terreno y estructuras.
177. Añadir pruebas de integración con el módulo consumidor — generación del terreno y estructuras.
178. Añadir pruebas deterministas con semillas y fixtures fijos — generación del terreno y estructuras.
179. Añadir pruebas basadas en propiedades para combinaciones aleatorias — generación del terreno y estructuras.
180. Añadir fuzzing de parsers y fronteras externas — generación del terreno y estructuras.
181. Comprobar overflow, underflow y conversiones de tipos — generación del terreno y estructuras.
182. Comprobar que la memoria reservada siempre se libera — generación del terreno y estructuras.
183. Comprobar que liberar recursos repetidamente es seguro — generación del terreno y estructuras.
184. Evitar copias temporales innecesarias en rutas calientes — generación del terreno y estructuras.
185. Establecer presupuestos máximos de memoria y trabajo — generación del terreno y estructuras.
186. Medir latencia media, p95 y p99 por operación — generación del terreno y estructuras.
187. Medir asignaciones, bytes procesados y picos de memoria — generación del terreno y estructuras.
188. Separar trabajo crítico de tareas diferibles — generación del terreno y estructuras.
189. Definir límites de cola y política de backpressure — generación del terreno y estructuras.
190. Cancelar tareas obsoletas al cambiar el estado de mundo — generación del terreno y estructuras.
191. Evitar condiciones de carrera entre productor y consumidor — generación del terreno y estructuras.
192. Definir propiedad única de los recursos y sus hilos — generación del terreno y estructuras.
193. Recuperar el estado anterior si falla la publicación de resultados — generación del terreno y estructuras.
194. Registrar errores con contexto suficiente para reproducirlos — generación del terreno y estructuras.
195. Separar errores recuperables de fallos fatales — generación del terreno y estructuras.
196. Añadir contadores de éxito, fallo, reintento y descarte — generación del terreno y estructuras.
197. Probar suspensión, reanudación y cierre ordenado — generación del terreno y estructuras.
198. Probar pérdida y recreación de recursos del sistema — generación del terreno y estructuras.
199. Comprobar compatibilidad entre versiones de datos — generación del terreno y estructuras.
200. Documentar límites conocidos y comportamiento de fallback — generación del terreno y estructuras.
201. Agregar el conjunto de pruebas a la puerta obligatoria de CI — generación del terreno y estructuras.

## Biomas, clima y ecosistemas — Fase 2

202. Definir contrato de entradas, salidas y estados válidos — biomas, clima y ecosistemas.
203. Documentar invariantes que nunca deben romperse — biomas, clima y ecosistemas.
204. Validar límites, tamaños y valores no finitos — biomas, clima y ecosistemas.
205. Rechazar identificadores y referencias desconocidas de forma segura — biomas, clima y ecosistemas.
206. Evitar mutaciones parciales cuando una operación falla — biomas, clima y ecosistemas.
207. Añadir pruebas unitarias de rutas correctas — biomas, clima y ecosistemas.
208. Añadir pruebas de entradas vacías y límites extremos — biomas, clima y ecosistemas.
209. Añadir pruebas de estados inválidos y datos corruptos — biomas, clima y ecosistemas.
210. Añadir pruebas de regresión para fallos ya corregidos — biomas, clima y ecosistemas.
211. Añadir pruebas de integración con el módulo consumidor — biomas, clima y ecosistemas.
212. Añadir pruebas deterministas con semillas y fixtures fijos — biomas, clima y ecosistemas.
213. Añadir pruebas basadas en propiedades para combinaciones aleatorias — biomas, clima y ecosistemas.
214. Añadir fuzzing de parsers y fronteras externas — biomas, clima y ecosistemas.
215. Comprobar overflow, underflow y conversiones de tipos — biomas, clima y ecosistemas.
216. Comprobar que la memoria reservada siempre se libera — biomas, clima y ecosistemas.
217. Comprobar que liberar recursos repetidamente es seguro — biomas, clima y ecosistemas.
218. Evitar copias temporales innecesarias en rutas calientes — biomas, clima y ecosistemas.
219. Establecer presupuestos máximos de memoria y trabajo — biomas, clima y ecosistemas.
220. Medir latencia media, p95 y p99 por operación — biomas, clima y ecosistemas.
221. Medir asignaciones, bytes procesados y picos de memoria — biomas, clima y ecosistemas.
222. Separar trabajo crítico de tareas diferibles — biomas, clima y ecosistemas.
223. Definir límites de cola y política de backpressure — biomas, clima y ecosistemas.
224. Cancelar tareas obsoletas al cambiar el estado de mundo — biomas, clima y ecosistemas.
225. Evitar condiciones de carrera entre productor y consumidor — biomas, clima y ecosistemas.
226. Definir propiedad única de los recursos y sus hilos — biomas, clima y ecosistemas.
227. Recuperar el estado anterior si falla la publicación de resultados — biomas, clima y ecosistemas.
228. Registrar errores con contexto suficiente para reproducirlos — biomas, clima y ecosistemas.
229. Separar errores recuperables de fallos fatales — biomas, clima y ecosistemas.
230. Añadir contadores de éxito, fallo, reintento y descarte — biomas, clima y ecosistemas.
231. Probar suspensión, reanudación y cierre ordenado — biomas, clima y ecosistemas.
232. Probar pérdida y recreación de recursos del sistema — biomas, clima y ecosistemas.
233. Comprobar compatibilidad entre versiones de datos — biomas, clima y ecosistemas.
234. Documentar límites conocidos y comportamiento de fallback — biomas, clima y ecosistemas.
235. Agregar el conjunto de pruebas a la puerta obligatoria de CI — biomas, clima y ecosistemas.

## Entidades, física e inteligencia — Fase 2

236. Definir contrato de entradas, salidas y estados válidos — entidades, física e inteligencia.
237. Documentar invariantes que nunca deben romperse — entidades, física e inteligencia.
238. Validar límites, tamaños y valores no finitos — entidades, física e inteligencia.
239. Rechazar identificadores y referencias desconocidas de forma segura — entidades, física e inteligencia.
240. Evitar mutaciones parciales cuando una operación falla — entidades, física e inteligencia.
241. Añadir pruebas unitarias de rutas correctas — entidades, física e inteligencia.
242. Añadir pruebas de entradas vacías y límites extremos — entidades, física e inteligencia.
243. Añadir pruebas de estados inválidos y datos corruptos — entidades, física e inteligencia.
244. Añadir pruebas de regresión para fallos ya corregidos — entidades, física e inteligencia.
245. Añadir pruebas de integración con el módulo consumidor — entidades, física e inteligencia.
246. Añadir pruebas deterministas con semillas y fixtures fijos — entidades, física e inteligencia.
247. Añadir pruebas basadas en propiedades para combinaciones aleatorias — entidades, física e inteligencia.
248. Añadir fuzzing de parsers y fronteras externas — entidades, física e inteligencia.
249. Comprobar overflow, underflow y conversiones de tipos — entidades, física e inteligencia.
250. Comprobar que la memoria reservada siempre se libera — entidades, física e inteligencia.
251. Comprobar que liberar recursos repetidamente es seguro — entidades, física e inteligencia.
252. Evitar copias temporales innecesarias en rutas calientes — entidades, física e inteligencia.
253. Establecer presupuestos máximos de memoria y trabajo — entidades, física e inteligencia.
254. Medir latencia media, p95 y p99 por operación — entidades, física e inteligencia.
255. Medir asignaciones, bytes procesados y picos de memoria — entidades, física e inteligencia.
256. Separar trabajo crítico de tareas diferibles — entidades, física e inteligencia.
257. Definir límites de cola y política de backpressure — entidades, física e inteligencia.
258. Cancelar tareas obsoletas al cambiar el estado de mundo — entidades, física e inteligencia.
259. Evitar condiciones de carrera entre productor y consumidor — entidades, física e inteligencia.
260. Definir propiedad única de los recursos y sus hilos — entidades, física e inteligencia.
261. Recuperar el estado anterior si falla la publicación de resultados — entidades, física e inteligencia.
262. Registrar errores con contexto suficiente para reproducirlos — entidades, física e inteligencia.
263. Separar errores recuperables de fallos fatales — entidades, física e inteligencia.
264. Añadir contadores de éxito, fallo, reintento y descarte — entidades, física e inteligencia.
265. Probar suspensión, reanudación y cierre ordenado — entidades, física e inteligencia.
266. Probar pérdida y recreación de recursos del sistema — entidades, física e inteligencia.
267. Comprobar compatibilidad entre versiones de datos — entidades, física e inteligencia.
268. Documentar límites conocidos y comportamiento de fallback — entidades, física e inteligencia.

## Inventario, objetos y fabricación — Fase 2

269. Definir contrato de entradas, salidas y estados válidos — inventario, objetos y fabricación.
270. Documentar invariantes que nunca deben romperse — inventario, objetos y fabricación.
271. Validar límites, tamaños y valores no finitos — inventario, objetos y fabricación.
272. Rechazar identificadores y referencias desconocidas de forma segura — inventario, objetos y fabricación.
273. Evitar mutaciones parciales cuando una operación falla — inventario, objetos y fabricación.
274. Añadir pruebas unitarias de rutas correctas — inventario, objetos y fabricación.
275. Añadir pruebas de entradas vacías y límites extremos — inventario, objetos y fabricación.
276. Añadir pruebas de estados inválidos y datos corruptos — inventario, objetos y fabricación.
277. Añadir pruebas de regresión para fallos ya corregidos — inventario, objetos y fabricación.
278. Añadir pruebas de integración con el módulo consumidor — inventario, objetos y fabricación.
279. Añadir pruebas deterministas con semillas y fixtures fijos — inventario, objetos y fabricación.
280. Añadir pruebas basadas en propiedades para combinaciones aleatorias — inventario, objetos y fabricación.
281. Añadir fuzzing de parsers y fronteras externas — inventario, objetos y fabricación.
282. Comprobar overflow, underflow y conversiones de tipos — inventario, objetos y fabricación.
283. Comprobar que la memoria reservada siempre se libera — inventario, objetos y fabricación.
284. Comprobar que liberar recursos repetidamente es seguro — inventario, objetos y fabricación.
285. Evitar copias temporales innecesarias en rutas calientes — inventario, objetos y fabricación.
286. Establecer presupuestos máximos de memoria y trabajo — inventario, objetos y fabricación.
287. Medir latencia media, p95 y p99 por operación — inventario, objetos y fabricación.
288. Medir asignaciones, bytes procesados y picos de memoria — inventario, objetos y fabricación.
289. Separar trabajo crítico de tareas diferibles — inventario, objetos y fabricación.
290. Definir límites de cola y política de backpressure — inventario, objetos y fabricación.
291. Cancelar tareas obsoletas al cambiar el estado de mundo — inventario, objetos y fabricación.
292. Evitar condiciones de carrera entre productor y consumidor — inventario, objetos y fabricación.
293. Definir propiedad única de los recursos y sus hilos — inventario, objetos y fabricación.
294. Recuperar el estado anterior si falla la publicación de resultados — inventario, objetos y fabricación.
295. Registrar errores con contexto suficiente para reproducirlos — inventario, objetos y fabricación.
296. Separar errores recuperables de fallos fatales — inventario, objetos y fabricación.
297. Añadir contadores de éxito, fallo, reintento y descarte — inventario, objetos y fabricación.
298. Probar suspensión, reanudación y cierre ordenado — inventario, objetos y fabricación.
299. Probar pérdida y recreación de recursos del sistema — inventario, objetos y fabricación.
300. Comprobar compatibilidad entre versiones de datos — inventario, objetos y fabricación.
301. Documentar límites conocidos y comportamiento de fallback — inventario, objetos y fabricación.

## Mods, dependencias y multijugador LAN — Fase 2

302. Definir contrato de entradas, salidas y estados válidos — mods, dependencias y multijugador lan.
303. Documentar invariantes que nunca deben romperse — mods, dependencias y multijugador lan.
304. Validar límites, tamaños y valores no finitos — mods, dependencias y multijugador lan.
305. Rechazar identificadores y referencias desconocidas de forma segura — mods, dependencias y multijugador lan.
306. Evitar mutaciones parciales cuando una operación falla — mods, dependencias y multijugador lan.
307. Añadir pruebas unitarias de rutas correctas — mods, dependencias y multijugador lan.
308. Añadir pruebas de entradas vacías y límites extremos — mods, dependencias y multijugador lan.
309. Añadir pruebas de estados inválidos y datos corruptos — mods, dependencias y multijugador lan.
310. Añadir pruebas de regresión para fallos ya corregidos — mods, dependencias y multijugador lan.
311. Añadir pruebas de integración con el módulo consumidor — mods, dependencias y multijugador lan.
312. Añadir pruebas deterministas con semillas y fixtures fijos — mods, dependencias y multijugador lan.
313. Añadir pruebas basadas en propiedades para combinaciones aleatorias — mods, dependencias y multijugador lan.
314. Añadir fuzzing de parsers y fronteras externas — mods, dependencias y multijugador lan.
315. Comprobar overflow, underflow y conversiones de tipos — mods, dependencias y multijugador lan.
316. Comprobar que la memoria reservada siempre se libera — mods, dependencias y multijugador lan.
317. Comprobar que liberar recursos repetidamente es seguro — mods, dependencias y multijugador lan.
318. Evitar copias temporales innecesarias en rutas calientes — mods, dependencias y multijugador lan.
319. Establecer presupuestos máximos de memoria y trabajo — mods, dependencias y multijugador lan.
320. Medir latencia media, p95 y p99 por operación — mods, dependencias y multijugador lan.
321. Medir asignaciones, bytes procesados y picos de memoria — mods, dependencias y multijugador lan.
322. Separar trabajo crítico de tareas diferibles — mods, dependencias y multijugador lan.
323. Definir límites de cola y política de backpressure — mods, dependencias y multijugador lan.
324. Cancelar tareas obsoletas al cambiar el estado de mundo — mods, dependencias y multijugador lan.
325. Evitar condiciones de carrera entre productor y consumidor — mods, dependencias y multijugador lan.
326. Definir propiedad única de los recursos y sus hilos — mods, dependencias y multijugador lan.
327. Recuperar el estado anterior si falla la publicación de resultados — mods, dependencias y multijugador lan.
328. Registrar errores con contexto suficiente para reproducirlos — mods, dependencias y multijugador lan.
329. Separar errores recuperables de fallos fatales — mods, dependencias y multijugador lan.
330. Añadir contadores de éxito, fallo, reintento y descarte — mods, dependencias y multijugador lan.
331. Probar suspensión, reanudación y cierre ordenado — mods, dependencias y multijugador lan.
332. Probar pérdida y recreación de recursos del sistema — mods, dependencias y multijugador lan.
333. Comprobar compatibilidad entre versiones de datos — mods, dependencias y multijugador lan.
334. Documentar límites conocidos y comportamiento de fallback — mods, dependencias y multijugador lan.

## Interfaces, controles y navegación móvil — Fase 3

335. Definir contrato de entradas, salidas y estados válidos — interfaces, controles y navegación móvil.
336. Documentar invariantes que nunca deben romperse — interfaces, controles y navegación móvil.
337. Validar límites, tamaños y valores no finitos — interfaces, controles y navegación móvil.
338. Rechazar identificadores y referencias desconocidas de forma segura — interfaces, controles y navegación móvil.
339. Evitar mutaciones parciales cuando una operación falla — interfaces, controles y navegación móvil.
340. Añadir pruebas unitarias de rutas correctas — interfaces, controles y navegación móvil.
341. Añadir pruebas de entradas vacías y límites extremos — interfaces, controles y navegación móvil.
342. Añadir pruebas de estados inválidos y datos corruptos — interfaces, controles y navegación móvil.
343. Añadir pruebas de regresión para fallos ya corregidos — interfaces, controles y navegación móvil.
344. Añadir pruebas de integración con el módulo consumidor — interfaces, controles y navegación móvil.
345. Añadir pruebas deterministas con semillas y fixtures fijos — interfaces, controles y navegación móvil.
346. Añadir pruebas basadas en propiedades para combinaciones aleatorias — interfaces, controles y navegación móvil.
347. Añadir fuzzing de parsers y fronteras externas — interfaces, controles y navegación móvil.
348. Comprobar overflow, underflow y conversiones de tipos — interfaces, controles y navegación móvil.
349. Comprobar que la memoria reservada siempre se libera — interfaces, controles y navegación móvil.
350. Comprobar que liberar recursos repetidamente es seguro — interfaces, controles y navegación móvil.
351. Evitar copias temporales innecesarias en rutas calientes — interfaces, controles y navegación móvil.
352. Establecer presupuestos máximos de memoria y trabajo — interfaces, controles y navegación móvil.
353. Medir latencia media, p95 y p99 por operación — interfaces, controles y navegación móvil.
354. Medir asignaciones, bytes procesados y picos de memoria — interfaces, controles y navegación móvil.
355. Separar trabajo crítico de tareas diferibles — interfaces, controles y navegación móvil.
356. Definir límites de cola y política de backpressure — interfaces, controles y navegación móvil.
357. Cancelar tareas obsoletas al cambiar el estado de mundo — interfaces, controles y navegación móvil.
358. Evitar condiciones de carrera entre productor y consumidor — interfaces, controles y navegación móvil.
359. Definir propiedad única de los recursos y sus hilos — interfaces, controles y navegación móvil.
360. Recuperar el estado anterior si falla la publicación de resultados — interfaces, controles y navegación móvil.
361. Registrar errores con contexto suficiente para reproducirlos — interfaces, controles y navegación móvil.
362. Separar errores recuperables de fallos fatales — interfaces, controles y navegación móvil.
363. Añadir contadores de éxito, fallo, reintento y descarte — interfaces, controles y navegación móvil.
364. Probar suspensión, reanudación y cierre ordenado — interfaces, controles y navegación móvil.
365. Probar pérdida y recreación de recursos del sistema — interfaces, controles y navegación móvil.
366. Comprobar compatibilidad entre versiones de datos — interfaces, controles y navegación móvil.
367. Documentar límites conocidos y comportamiento de fallback — interfaces, controles y navegación móvil.
368. Agregar el conjunto de pruebas a la puerta obligatoria de CI — interfaces, controles y navegación móvil.

## Animaciones, audio y efectos visuales — Fase 3

369. Definir contrato de entradas, salidas y estados válidos — animaciones, audio y efectos visuales.
370. Documentar invariantes que nunca deben romperse — animaciones, audio y efectos visuales.
371. Validar límites, tamaños y valores no finitos — animaciones, audio y efectos visuales.
372. Rechazar identificadores y referencias desconocidas de forma segura — animaciones, audio y efectos visuales.
373. Evitar mutaciones parciales cuando una operación falla — animaciones, audio y efectos visuales.
374. Añadir pruebas unitarias de rutas correctas — animaciones, audio y efectos visuales.
375. Añadir pruebas de entradas vacías y límites extremos — animaciones, audio y efectos visuales.
376. Añadir pruebas de estados inválidos y datos corruptos — animaciones, audio y efectos visuales.
377. Añadir pruebas de regresión para fallos ya corregidos — animaciones, audio y efectos visuales.
378. Añadir pruebas de integración con el módulo consumidor — animaciones, audio y efectos visuales.
379. Añadir pruebas deterministas con semillas y fixtures fijos — animaciones, audio y efectos visuales.
380. Añadir pruebas basadas en propiedades para combinaciones aleatorias — animaciones, audio y efectos visuales.
381. Añadir fuzzing de parsers y fronteras externas — animaciones, audio y efectos visuales.
382. Comprobar overflow, underflow y conversiones de tipos — animaciones, audio y efectos visuales.
383. Comprobar que la memoria reservada siempre se libera — animaciones, audio y efectos visuales.
384. Comprobar que liberar recursos repetidamente es seguro — animaciones, audio y efectos visuales.
385. Evitar copias temporales innecesarias en rutas calientes — animaciones, audio y efectos visuales.
386. Establecer presupuestos máximos de memoria y trabajo — animaciones, audio y efectos visuales.
387. Medir latencia media, p95 y p99 por operación — animaciones, audio y efectos visuales.
388. Medir asignaciones, bytes procesados y picos de memoria — animaciones, audio y efectos visuales.
389. Separar trabajo crítico de tareas diferibles — animaciones, audio y efectos visuales.
390. Definir límites de cola y política de backpressure — animaciones, audio y efectos visuales.
391. Cancelar tareas obsoletas al cambiar el estado de mundo — animaciones, audio y efectos visuales.
392. Evitar condiciones de carrera entre productor y consumidor — animaciones, audio y efectos visuales.
393. Definir propiedad única de los recursos y sus hilos — animaciones, audio y efectos visuales.
394. Recuperar el estado anterior si falla la publicación de resultados — animaciones, audio y efectos visuales.
395. Registrar errores con contexto suficiente para reproducirlos — animaciones, audio y efectos visuales.
396. Separar errores recuperables de fallos fatales — animaciones, audio y efectos visuales.
397. Añadir contadores de éxito, fallo, reintento y descarte — animaciones, audio y efectos visuales.
398. Probar suspensión, reanudación y cierre ordenado — animaciones, audio y efectos visuales.
399. Probar pérdida y recreación de recursos del sistema — animaciones, audio y efectos visuales.
400. Comprobar compatibilidad entre versiones de datos — animaciones, audio y efectos visuales.
401. Documentar límites conocidos y comportamiento de fallback — animaciones, audio y efectos visuales.

## Accesibilidad, localización y UX — Fase 3

402. Definir contrato de entradas, salidas y estados válidos — accesibilidad, localización y ux.
403. Documentar invariantes que nunca deben romperse — accesibilidad, localización y ux.
404. Validar límites, tamaños y valores no finitos — accesibilidad, localización y ux.
405. Rechazar identificadores y referencias desconocidas de forma segura — accesibilidad, localización y ux.
406. Evitar mutaciones parciales cuando una operación falla — accesibilidad, localización y ux.
407. Añadir pruebas unitarias de rutas correctas — accesibilidad, localización y ux.
408. Añadir pruebas de entradas vacías y límites extremos — accesibilidad, localización y ux.
409. Añadir pruebas de estados inválidos y datos corruptos — accesibilidad, localización y ux.
410. Añadir pruebas de regresión para fallos ya corregidos — accesibilidad, localización y ux.
411. Añadir pruebas de integración con el módulo consumidor — accesibilidad, localización y ux.
412. Añadir pruebas deterministas con semillas y fixtures fijos — accesibilidad, localización y ux.
413. Añadir pruebas basadas en propiedades para combinaciones aleatorias — accesibilidad, localización y ux.
414. Añadir fuzzing de parsers y fronteras externas — accesibilidad, localización y ux.
415. Comprobar overflow, underflow y conversiones de tipos — accesibilidad, localización y ux.
416. Comprobar que la memoria reservada siempre se libera — accesibilidad, localización y ux.
417. Comprobar que liberar recursos repetidamente es seguro — accesibilidad, localización y ux.
418. Evitar copias temporales innecesarias en rutas calientes — accesibilidad, localización y ux.
419. Establecer presupuestos máximos de memoria y trabajo — accesibilidad, localización y ux.
420. Medir latencia media, p95 y p99 por operación — accesibilidad, localización y ux.
421. Medir asignaciones, bytes procesados y picos de memoria — accesibilidad, localización y ux.
422. Separar trabajo crítico de tareas diferibles — accesibilidad, localización y ux.
423. Definir límites de cola y política de backpressure — accesibilidad, localización y ux.
424. Cancelar tareas obsoletas al cambiar el estado de mundo — accesibilidad, localización y ux.
425. Evitar condiciones de carrera entre productor y consumidor — accesibilidad, localización y ux.
426. Definir propiedad única de los recursos y sus hilos — accesibilidad, localización y ux.
427. Recuperar el estado anterior si falla la publicación de resultados — accesibilidad, localización y ux.
428. Registrar errores con contexto suficiente para reproducirlos — accesibilidad, localización y ux.
429. Separar errores recuperables de fallos fatales — accesibilidad, localización y ux.
430. Añadir contadores de éxito, fallo, reintento y descarte — accesibilidad, localización y ux.
431. Probar suspensión, reanudación y cierre ordenado — accesibilidad, localización y ux.
432. Probar pérdida y recreación de recursos del sistema — accesibilidad, localización y ux.
433. Comprobar compatibilidad entre versiones de datos — accesibilidad, localización y ux.
434. Documentar límites conocidos y comportamiento de fallback — accesibilidad, localización y ux.

## Catálogo, assets y compatibilidad de contenido — Fase 3

435. Definir contrato de entradas, salidas y estados válidos — catálogo, assets y compatibilidad de contenido.
436. Documentar invariantes que nunca deben romperse — catálogo, assets y compatibilidad de contenido.
437. Validar límites, tamaños y valores no finitos — catálogo, assets y compatibilidad de contenido.
438. Rechazar identificadores y referencias desconocidas de forma segura — catálogo, assets y compatibilidad de contenido.
439. Evitar mutaciones parciales cuando una operación falla — catálogo, assets y compatibilidad de contenido.
440. Añadir pruebas unitarias de rutas correctas — catálogo, assets y compatibilidad de contenido.
441. Añadir pruebas de entradas vacías y límites extremos — catálogo, assets y compatibilidad de contenido.
442. Añadir pruebas de estados inválidos y datos corruptos — catálogo, assets y compatibilidad de contenido.
443. Añadir pruebas de regresión para fallos ya corregidos — catálogo, assets y compatibilidad de contenido.
444. Añadir pruebas de integración con el módulo consumidor — catálogo, assets y compatibilidad de contenido.
445. Añadir pruebas deterministas con semillas y fixtures fijos — catálogo, assets y compatibilidad de contenido.
446. Añadir pruebas basadas en propiedades para combinaciones aleatorias — catálogo, assets y compatibilidad de contenido.
447. Añadir fuzzing de parsers y fronteras externas — catálogo, assets y compatibilidad de contenido.
448. Comprobar overflow, underflow y conversiones de tipos — catálogo, assets y compatibilidad de contenido.
449. Comprobar que la memoria reservada siempre se libera — catálogo, assets y compatibilidad de contenido.
450. Comprobar que liberar recursos repetidamente es seguro — catálogo, assets y compatibilidad de contenido.
451. Evitar copias temporales innecesarias en rutas calientes — catálogo, assets y compatibilidad de contenido.
452. Establecer presupuestos máximos de memoria y trabajo — catálogo, assets y compatibilidad de contenido.
453. Medir latencia media, p95 y p99 por operación — catálogo, assets y compatibilidad de contenido.
454. Medir asignaciones, bytes procesados y picos de memoria — catálogo, assets y compatibilidad de contenido.
455. Separar trabajo crítico de tareas diferibles — catálogo, assets y compatibilidad de contenido.
456. Definir límites de cola y política de backpressure — catálogo, assets y compatibilidad de contenido.
457. Cancelar tareas obsoletas al cambiar el estado de mundo — catálogo, assets y compatibilidad de contenido.
458. Evitar condiciones de carrera entre productor y consumidor — catálogo, assets y compatibilidad de contenido.
459. Definir propiedad única de los recursos y sus hilos — catálogo, assets y compatibilidad de contenido.
460. Recuperar el estado anterior si falla la publicación de resultados — catálogo, assets y compatibilidad de contenido.
461. Registrar errores con contexto suficiente para reproducirlos — catálogo, assets y compatibilidad de contenido.
462. Separar errores recuperables de fallos fatales — catálogo, assets y compatibilidad de contenido.
463. Añadir contadores de éxito, fallo, reintento y descarte — catálogo, assets y compatibilidad de contenido.
464. Probar suspensión, reanudación y cierre ordenado — catálogo, assets y compatibilidad de contenido.
465. Probar pérdida y recreación de recursos del sistema — catálogo, assets y compatibilidad de contenido.
466. Comprobar compatibilidad entre versiones de datos — catálogo, assets y compatibilidad de contenido.
467. Documentar límites conocidos y comportamiento de fallback — catálogo, assets y compatibilidad de contenido.

## CI, seguridad, firma y distribución — Fase 3

468. Definir contrato de entradas, salidas y estados válidos — ci, seguridad, firma y distribución.
469. Documentar invariantes que nunca deben romperse — ci, seguridad, firma y distribución.
470. Validar límites, tamaños y valores no finitos — ci, seguridad, firma y distribución.
471. Rechazar identificadores y referencias desconocidas de forma segura — ci, seguridad, firma y distribución.
472. Evitar mutaciones parciales cuando una operación falla — ci, seguridad, firma y distribución.
473. Añadir pruebas unitarias de rutas correctas — ci, seguridad, firma y distribución.
474. Añadir pruebas de entradas vacías y límites extremos — ci, seguridad, firma y distribución.
475. Añadir pruebas de estados inválidos y datos corruptos — ci, seguridad, firma y distribución.
476. Añadir pruebas de regresión para fallos ya corregidos — ci, seguridad, firma y distribución.
477. Añadir pruebas de integración con el módulo consumidor — ci, seguridad, firma y distribución.
478. Añadir pruebas deterministas con semillas y fixtures fijos — ci, seguridad, firma y distribución.
479. Añadir pruebas basadas en propiedades para combinaciones aleatorias — ci, seguridad, firma y distribución.
480. Añadir fuzzing de parsers y fronteras externas — ci, seguridad, firma y distribución.
481. Comprobar overflow, underflow y conversiones de tipos — ci, seguridad, firma y distribución.
482. Comprobar que la memoria reservada siempre se libera — ci, seguridad, firma y distribución.
483. Comprobar que liberar recursos repetidamente es seguro — ci, seguridad, firma y distribución.
484. Evitar copias temporales innecesarias en rutas calientes — ci, seguridad, firma y distribución.
485. Establecer presupuestos máximos de memoria y trabajo — ci, seguridad, firma y distribución.
486. Medir latencia media, p95 y p99 por operación — ci, seguridad, firma y distribución.
487. Medir asignaciones, bytes procesados y picos de memoria — ci, seguridad, firma y distribución.
488. Separar trabajo crítico de tareas diferibles — ci, seguridad, firma y distribución.
489. Definir límites de cola y política de backpressure — ci, seguridad, firma y distribución.
490. Cancelar tareas obsoletas al cambiar el estado de mundo — ci, seguridad, firma y distribución.
491. Evitar condiciones de carrera entre productor y consumidor — ci, seguridad, firma y distribución.
492. Definir propiedad única de los recursos y sus hilos — ci, seguridad, firma y distribución.
493. Recuperar el estado anterior si falla la publicación de resultados — ci, seguridad, firma y distribución.
494. Registrar errores con contexto suficiente para reproducirlos — ci, seguridad, firma y distribución.
495. Separar errores recuperables de fallos fatales — ci, seguridad, firma y distribución.
496. Añadir contadores de éxito, fallo, reintento y descarte — ci, seguridad, firma y distribución.
497. Probar suspensión, reanudación y cierre ordenado — ci, seguridad, firma y distribución.
498. Probar pérdida y recreación de recursos del sistema — ci, seguridad, firma y distribución.
499. Comprobar compatibilidad entre versiones de datos — ci, seguridad, firma y distribución.
500. Documentar límites conocidos y comportamiento de fallback — ci, seguridad, firma y distribución.

## Estado de ejecución de la Fase 1

- [x] Rama independiente creada desde la Release 1.0.2.
- [x] MF-003 cerrado como CORREGIDO según confirmación del usuario.
- [x] Cuatro pruebas nuevas para la frontera FFI del mesher: entradas nulas/tamaño incorrecto, ownership, liberación repetida y liberación con puntero nulo.
- [ ] Ejecutar `cargo test` y `tests/run-world-tests.sh` en CI y corregir cualquier fallo. La CI de esta rama quedó cancelada al encadenarse varios commits; se requiere una ejecución completa posterior.
- [ ] Completar las restantes mejoras 1–167; no se marcarán como terminadas solo por estar planificadas.
- [ ] Generar APK 1.0.3 firmada y verificar actualización sin desinstalar sobre 1.0.2.
- [ ] Comparar inventario de archivos/assets y probar mundos anteriores.
- [ ] Prueba en Android físico y revisión de logs/perfil.

## Límites y criterios

- El usuario confirma que el fallo de caras fantasma de 1.0.2 está solucionado. Las pruebas nuevas protegen la frontera Rust/C, no sustituyen una prueba visual del juego.
- La capa GLES, el ciclo de vida Android y la mayor parte del mundo siguen en C++; Rust no se presentará como migración completa.
- La Fase 1 no se declarará completa hasta cerrar los 167 puntos, superar CI y verificar una APK candidata. La rama separada evita tocar la Release base mientras tanto.
