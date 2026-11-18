# IFJ-PROJECT-2026

## Navod k spusteni

```sh
make
./ifj26 < examples/factorial.scala
./ifj26 --tokens < examples/factorial.scala
./ifj26 --ast < examples/factorial.scala
./ifj26 --semantic < examples/factorial.scala
```

```sh
printf '1 + 2.0 * 3\n' | ./ifj26 --expression-type
printf '1 < 2\n' | ./ifj26 --condition-type
printf -- '-(1 + 2) * 3\n' | ./ifj26 --expression
```
