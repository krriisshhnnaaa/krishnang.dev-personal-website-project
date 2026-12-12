import React from 'react'
interface User {
    id : number;
    name : string ;



}
const NewUsersPage = () => {
    const res = await fetch('https://jsonplaceholder.typicode.com/posts/1')
    const users: User[] = await res.json();

    return (
    <div>
        <h1>Users</h1>
        <ul>
        {users.map(user=> <li key ={user.id}>{user.name</li>)}

        </ul>
    </div>
  )
}

export default NewUsersPage
